package dev.betterendfield.next;

/** One call, used while the visible game holds a binding to the module process. */
interface IFrameworkBootstrap {
    boolean resume() = 1;
}
