package dev.betterendfield.next;

import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.os.Process;
import android.util.Log;

/**
 * The visible game binds here so the module process may resume
 * {@link FrameworkBootstrapActivity}. The activity itself is not exported.
 * A foreground binding is what Android accepts as the reason a background
 * module process may start its own activity.
 */
public final class FrameworkBootstrapService extends Service {
    private final IFrameworkBootstrap.Stub binder = new IFrameworkBootstrap.Stub() {
        @Override public boolean resume() {
            if (!allowed()) return false;
            try {
                startActivity(new Intent(FrameworkBootstrapService.this, FrameworkBootstrapActivity.class)
                        .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION));
                return true;
            } catch (RuntimeException error) {
                Log.w("BetterEndfieldNext.Settings", "framework bootstrap start failed", error);
                return false;
            }
        }
    };

    @Override public IBinder onBind(Intent intent) {
        // onBind runs on the service main thread, outside the client's Binder
        // transaction, so getCallingUid() here is this process. The game check
        // belongs in resume(), which is the client transaction.
        return binder;
    }

    private boolean allowed() {
        int caller = Binder.getCallingUid();
        int owner = Process.myUid();
        if (caller % 100000 < 10000 || caller / 100000 != owner / 100000) return false;
        String[] packages = getPackageManager().getPackagesForUid(caller);
        return packages != null && packages.length == 1 && RuntimeJournalProvider.isGamePackage(packages[0]);
    }
}
