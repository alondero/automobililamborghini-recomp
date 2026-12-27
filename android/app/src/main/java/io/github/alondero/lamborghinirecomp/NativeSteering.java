package io.github.alondero.lamborghinirecomp;

/** Tells the game how far the on-screen stick is pushed sideways; see src/lambo_touch_steering.h. */
final class NativeSteering {
    private NativeSteering() {}

    /** Without the game library the stick still steers through the direction keys. */
    static void set(float amount) {
        try { nativeSet(amount); }
        catch (UnsatisfiedLinkError ignored) { }
    }

    private static native void nativeSet(float amount);
}
