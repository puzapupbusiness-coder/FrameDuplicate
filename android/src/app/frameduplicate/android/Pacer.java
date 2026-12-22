package app.frameduplicate.android;

import java.util.Arrays;

/**
 * Decides which moment of the game each display refresh shows.
 * We stay just far enough behind the game that the next picture is nearly always ready in time, judged by the
 * slower pictures of the last second, not by the average. After a hitch the picture does not jump to the present:
 * it carries on from where it was and catches up a little faster than normal.
 */
final class Pacer {
    private final double[] needs = new double[48];
    private int count;
    private double delay = 0.03;
    private double head;
    private boolean started;
    private double last;

    /** need: seconds from the time of the older picture until the pair was ready */
    void arrived(double need) {
        needs[count++ % needs.length] = need;
        double[] x = Arrays.copyOf(needs, Math.min(count, needs.length));
        Arrays.sort(x);
        delay = Math.min(Math.min(x[(int) (0.92 * (x.length - 1))], x[x.length / 2] * 1.6) + 0.001, 0.25);
    }

    double advance(double target, double refresh, double newest) {
        double goal = target - delay - refresh;
        double step = Math.min(Math.max(target - last, 0), 0.1);
        last = target;
        double h = goal;
        if (started && Math.abs(goal - head) < 0.25 + step) {
            double error = goal - (head + step);
            h = head + step * (1 + Math.min(Math.max(error * 6, -0.15), 0.6));
        }
        head = Math.min(h, newest);
        started = true;
        return head;
    }
}
