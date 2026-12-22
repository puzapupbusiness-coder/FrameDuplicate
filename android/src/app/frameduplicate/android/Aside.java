package app.frameduplicate.android;

/** Auto only: when the game alone already reaches the display's refresh rate, extra pictures add nothing but delay. */
final class Aside {
    private boolean active;
    private long since = -1;

    boolean update(boolean auto, float gameFps, float displayHz, long nowMs) {
        if (!auto || displayHz <= 0) {
            active = false;
            since = -1;
            return false;
        }
        final boolean wanted = gameFps > displayHz * (active ? 0.8f : 0.93f);
        if (wanted == active) {
            since = -1;
        } else if (since < 0) {
            since = nowMs;
        } else if (nowMs - since > (wanted ? 3000 : 600)) {
            active = wanted;
            since = -1;
        }
        return active;
    }
}
