package dev.betterendfield.next;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.net.Uri;
import org.json.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.*;

final class ThirdPartyModuleStore {
    static final String KEY="third_party_runtime";
    /** An installed module may be enabled while the game is running. */
    static String selectedRuntimeIndex(SharedPreferences settings) {
        String encoded=settings.getString(KEY,"");
        if(encoded==null || encoded.isEmpty())return "";
        try {
            JSONArray modules=new JSONObject(encoded).getJSONArray("modules");
            return modules.length()>0 ? encoded : "";
        } catch(Exception invalid) {return encoded;} // Keep invalid data visible to preparation diagnostics.
    }
    static File root(Context context) {return new File(context.getFilesDir(),"third-party");}
    private static JSONObject fresh() throws Exception {
        byte[] secret=new byte[32];new SecureRandom().nextBytes(secret);StringBuilder token=new StringBuilder();
        for(byte b:secret) token.append(String.format(Locale.ROOT,"%02x",b&255));
        // The schema still records a port. Android does not listen on it; the bridge is an abstract socket.
        return new JSONObject().put("schema",1).put("port",27531).put("token",token.toString()).put("modules",new JSONArray());
    }
    static synchronized JSONObject index(Context context) throws Exception {
        String source=FrameworkSettings.open(context).getString(KEY,"");
        if(source.isEmpty()) {JSONObject value=fresh();commit(context,"",value);return value;}
        if(source.getBytes(StandardCharsets.UTF_8).length>1024*1024) throw new IOException("模块索引过大");
        JSONObject index=new JSONObject(source);
        if(index.getInt("schema")!=1 || index.getInt("port")<1024 || index.getInt("port")>65535 || !index.getString("token").matches("[a-f0-9]{64}"))
            throw new IOException("模块索引不合法");
        JSONArray modules=index.getJSONArray("modules");HashSet<String> ids=new HashSet<>();
        for(int i=0;i<modules.length();++i) {
            JSONObject entry=modules.getJSONObject(i);String id=entry.getString("id"),generation=entry.getString("generation");
            ThirdPartyModulePackage.id(id,true);
            if(!ids.add(id.toLowerCase(Locale.ROOT)) || !generation.matches("[a-f0-9-]{36}") ||
                    !entry.getString("android_remote").equals("tpm-"+generation+".zip") || entry.getLong("archive_bytes")<=0 ||
                    entry.getLong("archive_bytes")>ThirdPartyModulePackage.LIMIT || !(entry.get("enabled") instanceof Boolean)) throw new IOException("模块记录不合法");
            if(entry.has("library_sha256") && !entry.getString("library_sha256").matches("[a-f0-9]{64}")) throw new IOException("模块哈希不合法");
            entry.getJSONObject("configuration");
            if(!new File(entry.getString("directory")).getCanonicalFile().equals(new File(new File(root(context),"packages"),generation).getCanonicalFile()))
                throw new IOException("模块目录不属于本机索引");
        }
        return index;
    }
    private static void durable(Context context,String value) throws Exception {
        File root=root(context);if(!root.isDirectory() && !root.mkdirs()) throw new IOException("无法创建模块配置目录");
        android.util.AtomicFile file=new android.util.AtomicFile(new File(root,"index.json"));FileOutputStream output=null;
        try {output=file.startWrite();output.write(value.getBytes(StandardCharsets.UTF_8));file.finishWrite(output);}
        catch(Exception error) {if(output!=null)file.failWrite(output);throw error;}
    }
    private static void commit(Context context,String previous,JSONObject next) throws Exception {
        String value=next.toString();if(value.getBytes(StandardCharsets.UTF_8).length>1024*1024) throw new IOException("模块配置超过 1 MiB");
        durable(context,value);SharedPreferences preferences=FrameworkSettings.open(context);
        if(!preferences.edit().putString(KEY,value).commit()) {
            durable(context,previous);preferences.edit().putString(KEY,previous).commit();throw new IOException("模块配置保存失败");
        }
    }
    static JSONObject find(JSONObject index,String id) throws Exception {
        JSONArray modules=index.getJSONArray("modules");
        for(int i=0;i<modules.length();++i)if(id.equals(modules.getJSONObject(i).getString("id")))return modules.getJSONObject(i);
        throw new IOException("模块已移除，请重新打开");
    }
    static JSONObject manifest(JSONObject entry) throws Exception {return ThirdPartyModulePackage.manifest(new File(entry.getString("directory")));}
    static synchronized void saveConfig(Context context,String id,JSONObject configuration) throws Exception {
        JSONObject index=index(context);String previous=index.toString();find(index,id).put("configuration",new JSONObject(configuration.toString()));commit(context,previous,index);
    }
    static synchronized void enabled(Context context,String id,boolean enabled) throws Exception {
        JSONObject index=index(context);String previous=index.toString();JSONObject record=find(index,id);
        if(enabled && !ThirdPartyModulePackage.supported(manifest(record)))throw new IOException("此包没有 Android 模块或网页入口");
        record.put("enabled",enabled);commit(context,previous,index);
    }
    static synchronized void move(Context context,String id,int direction) throws Exception {
        JSONObject index=index(context);String previous=index.toString();JSONArray records=index.getJSONArray("modules");int from=-1;
        for(int i=0;i<records.length();++i)if(records.getJSONObject(i).getString("id").equals(id))from=i;
        int to=from+direction;if(from<0 || to<0 || to>=records.length())return;
        Object entry=records.remove(from);JSONArray next=new JSONArray();
        for(int i=0;i<=records.length();++i) {if(i==to)next.put(entry);if(i<records.length())next.put(records.get(i));}
        index.put("modules",next);commit(context,previous,index);
    }
    static synchronized void remove(Context context,String id) throws Exception {
        JSONObject index=index(context);String previous=index.toString();JSONArray records=index.getJSONArray("modules");JSONObject entry=find(index,id);
        JSONArray retired=index.optJSONArray("retired_directories");if(retired==null){retired=new JSONArray();index.put("retired_directories",retired);}retired.put(entry.getString("directory"));
        for(int i=0;i<records.length();++i)if(records.getJSONObject(i).getString("id").equals(id)){records.remove(i);break;}
        commit(context,previous,index); // Keep immutable generations/remote ZIPs while a game can still read them.
    }
    static void deleteOwned(File path) {File[] children=path.listFiles();if(children!=null)for(File child:children)deleteOwned(child);path.delete();}
    static JSONObject importArchive(Context context,Uri uri) throws Exception {
        if (uri == null || !"content".equals(uri.getScheme()))
            throw new IOException("请选择内容提供器中的模块 ZIP");
        String generation=UUID.randomUUID().toString();
        File archives=new File(root(context),"archives");if(!archives.isDirectory() && !archives.mkdirs())throw new IOException("无法创建 ZIP 目录");
        File archive=new File(archives,generation+".zip"),directory=new File(new File(root(context),"packages"),generation);boolean published=false;
        try {
            try(InputStream input=context.getContentResolver().openInputStream(uri);FileOutputStream output=new FileOutputStream(archive)) {
                if(input==null)throw new IOException("无法读取模块 ZIP");byte[] buffer=new byte[65536];long bytes=0;int count;
                while((count=input.read(buffer))!=-1){bytes+=count;if(bytes>ThirdPartyModulePackage.LIMIT)throw new IOException("模块 ZIP 超过 256 MiB");output.write(buffer,0,count);}output.getFD().sync();
            }
            JSONObject manifest=ThirdPartyModulePackage.extract(archive,directory);String id=manifest.getString("id");
            String librarySha=librarySha(directory,manifest);
            String remote="tpm-"+generation+".zip";
            if(!FrameworkSettings.awaitConnection(()->{})) throw new IOException("等待框架服务连接超时");
            FrameworkSettings.publishThirdParty(archive,remote);
            synchronized(ThirdPartyModuleStore.class) {
                JSONObject index=index(context);String previous=index.toString();JSONArray modules=index.getJSONArray("modules");JSONObject old=null;int position=modules.length();
                for(int i=0;i<modules.length();++i)if(modules.getJSONObject(i).getString("id").equalsIgnoreCase(id)){old=modules.getJSONObject(i);position=i;break;}
                if(old!=null && !old.getString("id").equals(id))throw new IOException("模块 ID 仅大小写不同，无法更新");
                if(old==null && modules.length()>=128)throw new IOException("最多安装 128 个第三方模块");
                JSONObject result=new JSONObject().put("id",id).put("generation",generation).put("directory",directory.getCanonicalPath()).put("android_remote",remote)
                    .put("archive_bytes",archive.length()).put("enabled",old!=null && old.getBoolean("enabled") && ThirdPartyModulePackage.supported(manifest))
                    .put("configuration",old!=null?new JSONObject(old.getJSONObject("configuration").toString()):new JSONObject(manifest.optJSONObject("default_configuration")==null?"{}":manifest.getJSONObject("default_configuration").toString()));
                if(librarySha!=null) result.put("library_sha256",librarySha);
                if(old!=null) {JSONArray retired=index.optJSONArray("retired_directories");if(retired==null){retired=new JSONArray();index.put("retired_directories",retired);}retired.put(old.getString("directory"));modules.put(position,result);}else modules.put(result);
                commit(context,previous,index);published=true;return result;
            }
        } finally {if(!published){deleteOwned(directory);archive.delete();FrameworkSettings.removeThirdParty("tpm-"+generation+".zip");}}
    }
    static JSONObject runtime(Context context,String operation,String id,Object payload,String requestId) throws Exception {
        if(!operation.matches("[a-z]{1,16}")) throw new IOException("模块桥操作不正确");
        JSONObject index=index(context);find(index,id);
        String token=index.getString("token");
        byte[] body=null;
        String method="GET";
        if(!operation.equals("status")) {
            method="POST";
            JSONObject request=new JSONObject().put("module_id",id);
            if(operation.equals("send"))request.put("request_id",requestId).put("body",payload==null?JSONObject.NULL:payload);
            if(operation.equals("configure"))request.put("configuration",payload);
            body=request.toString().getBytes(StandardCharsets.UTF_8);
        }
        LocalSocket socket=new LocalSocket();
        try {
            socket.connect(new LocalSocketAddress(bridgeName(token),LocalSocketAddress.Namespace.ABSTRACT));
            socket.setSoTimeout(1500);
            OutputStream output=socket.getOutputStream();
            output.write(httpRequest(method,"/"+operation,token,body));
            output.flush();
            byte[] responseBytes=readHttpBody(socket.getInputStream(),1024*1024);
            JSONObject response=new JSONObject(new String(responseBytes,StandardCharsets.UTF_8));
            if(!operation.equals("status"))return response;
            JSONObject result=new JSONObject().put("connected",response.optBoolean("connected",true));JSONArray modules=response.optJSONArray("modules");
            if(modules!=null)for(int i=0;i<modules.length();++i)if(id.equals(modules.getJSONObject(i).optString("id")))result.put("module",modules.getJSONObject(i));
            return result;
        } finally {try{socket.close();}catch(IOException ignored){}}
    }
    /** Name of the abstract socket. It is a hash so the bearer token is not the visible name. */
    static String bridgeName(String token) throws Exception {return "be"+sha256(token.getBytes(StandardCharsets.UTF_8));}
    private static String librarySha(File directory,JSONObject manifest) throws Exception {
        JSONObject libraries=manifest.optJSONObject("libraries");
        if(libraries==null || !libraries.has("android-arm64")) return null;
        return sha256(ThirdPartyModulePackage.resource(directory,libraries.getString("android-arm64")));
    }
    private static String sha256(byte[] input) throws Exception {
        byte[] digest=MessageDigest.getInstance("SHA-256").digest(input);
        StringBuilder hex=new StringBuilder(digest.length*2);
        for(byte value:digest) hex.append(String.format(Locale.ROOT,"%02x",value&255));
        return hex.toString();
    }
    private static String sha256(File file) throws Exception {
        MessageDigest digest=MessageDigest.getInstance("SHA-256");
        try(InputStream input=new FileInputStream(file)) {
            byte[] buffer=new byte[65536];int count;
            while((count=input.read(buffer))!=-1) digest.update(buffer,0,count);
        }
        byte[] hashed=digest.digest();
        StringBuilder hex=new StringBuilder(hashed.length*2);
        for(byte value:hashed) hex.append(String.format(Locale.ROOT,"%02x",value&255));
        return hex.toString();
    }
    private static byte[] httpRequest(String method,String path,String token,byte[] body) {
        int length=body==null?0:body.length;
        byte[] head=(method+" "+path+" HTTP/1.1\r\nAuthorization: Bearer "+token+"\r\nContent-Length: "+length+"\r\nConnection: close\r\n\r\n").getBytes(StandardCharsets.US_ASCII);
        if(length==0) return head;
        byte[] all=new byte[head.length+length];
        System.arraycopy(head,0,all,0,head.length);System.arraycopy(body,0,all,head.length,length);
        return all;
    }
    private static byte[] readHttpBody(InputStream input,int limit) throws IOException {
        ByteArrayOutputStream raw=new ByteArrayOutputStream();
        byte[] buffer=new byte[8192];int headerEnd=-1;
        while(headerEnd<0) {
            int count=input.read(buffer);if(count<0) throw new IOException("模块桥响应不完整");
            if(raw.size()+count>16384) throw new IOException("模块桥响应头过大");
            raw.write(buffer,0,count);
            headerEnd=indexOf(raw.toByteArray(),"\r\n\r\n".getBytes(StandardCharsets.US_ASCII));
        }
        byte[] received=raw.toByteArray();
        int lineEnd=indexOf(received,"\r\n".getBytes(StandardCharsets.US_ASCII));
        if(lineEnd<12) throw new IOException("模块桥响应不完整");
        String status=new String(received,0,lineEnd,StandardCharsets.US_ASCII);
        if(!status.startsWith("HTTP/1.1 200 ")) throw new IOException("游戏模块桥未接受请求");
        int length=-1;
        int cursor=lineEnd+2;
        while(cursor+1<headerEnd) {
            int next=indexOf(received,"\r\n".getBytes(StandardCharsets.US_ASCII),cursor);
            if(next<0 || next>headerEnd) break;
            String header=new String(received,cursor,next-cursor,StandardCharsets.US_ASCII);
            int colon=header.indexOf(':');
            if(colon>0 && header.substring(0,colon).trim().equalsIgnoreCase("Content-Length")) {
                length=Integer.parseInt(header.substring(colon+1).trim());
            }
            cursor=next+2;
        }
        if(length<0 || length>limit) throw new IOException("模块响应过大");
        int have=received.length-(headerEnd+4);
        if(have>length) throw new IOException("模块桥响应不完整");
        byte[] body=new byte[length];
        System.arraycopy(received,headerEnd+4,body,0,have);
        int offset=have;
        while(offset<length) {
            int count=input.read(body,offset,length-offset);
            if(count<0) throw new IOException("模块桥响应不完整");
            offset+=count;
        }
        return body;
    }
    private static int indexOf(byte[] data,byte[] needle) {return indexOf(data,needle,0);}
    private static int indexOf(byte[] data,byte[] needle,int from) {
        for(int i=from;i+needle.length<=data.length;++i) {
            boolean match=true;
            for(int j=0;j<needle.length;++j) if(data[i+j]!=needle[j]) {match=false;break;}
            if(match) return i;
        }
        return -1;
    }
}
