package io.github.alondero.lamborghinirecomp;

/**
 * Whether a port menu owns input: the startup launcher, Settings, or one of their prompts.
 * The game library publishes this for its own input gate; GameActivity polls it so the
 * on-screen pad steps aside and the menu receives every touch.
 *
 * Kept apart from GameActivity so host tests can replace it without a native library
 * (tests/test_android_activity_lifecycle.py).
 */
final class NativeMenu {
    private NativeMenu() {}

    /** False until the game library is loaded, so the pad stays usable if it never is. */
    static boolean isOpen() {
        try {
            return nativeIsOpen();
        } catch (UnsatisfiedLinkError error) {
            return false;
        }
    }

    private static native boolean nativeIsOpen();
}
