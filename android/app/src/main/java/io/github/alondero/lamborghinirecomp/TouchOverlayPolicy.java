package io.github.alondero.lamborghinirecomp;

/**
 * Stored Touch controls preference and the rule that shows or hides the on-screen pad,
 * with no Android dependency so it can be tested on a plain JVM
 * (tests/test_android_touch_controls.py).
 *
 * Auto, the default, hides the pad while Android reports a device that SDL's own
 * Android joystick handler accepts. Auto also keeps the Menu button, because that
 * button is the only pointer route into the port's Settings overlay. Always and
 * Never are the player's explicit pad choices. Menu stays available in every mode,
 * including after the player's controller disconnects.
 *
 * While a port menu is open (the startup launcher, Settings or a prompt) the whole
 * pad steps aside in every mode, so each touch reaches the menu underneath. The
 * menu has its own close button.
 */
final class TouchOverlayPolicy {
    /** SharedPreferences file and key for the launcher's choice. */
    static final String STORE = "touch-controls";
    static final String KEY = "mode";
    static final String AUTO = "auto", ALWAYS = "always", NEVER = "never";
    /** Every choice, in the order the launcher offers them. */
    static final String[] MODES = {AUTO, ALWAYS, NEVER};

    private TouchOverlayPolicy() {}

    /** Missing or unknown stored values fall back to Auto, so a fresh install is fixed. */
    static String normalize(String stored) {
        return ALWAYS.equals(stored) || NEVER.equals(stored) ? stored : AUTO;
    }

    /** The launcher's label for a choice. */
    static String name(String stored) {
        switch (normalize(stored)) {
            case ALWAYS: return "Always";
            case NEVER: return "Never";
            default: return "Auto";
        }
    }

    /** One short sentence for the launcher, shown under the selected choice. */
    static String summary(String stored) {
        switch (normalize(stored)) {
            case ALWAYS: return "Always shown, even with a gamepad connected.";
            case NEVER: return "Driving controls hidden. The Menu button stays on screen.";
            default: return "Hidden while a gamepad is connected. The Menu button stays on screen.";
        }
    }

    /** True when the stick and buttons are drawn and claim touches. */
    static boolean controlsShown(String stored, boolean controllerConnected, boolean menuOpen) {
        if (menuOpen) return false;
        switch (normalize(stored)) {
            case ALWAYS: return true;
            case NEVER: return false;
            default: return !controllerConnected;
        }
    }

    /**
     * True when the Menu button stays drawn and tappable; the route into Settings while the
     * pad is hidden. An open menu already owns the screen, so the button hides with it.
     */
    static boolean menuShown(String stored, boolean menuOpen) {
        return !menuOpen;
    }
}
