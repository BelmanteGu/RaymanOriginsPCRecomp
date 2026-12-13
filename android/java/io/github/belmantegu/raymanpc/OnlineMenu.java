package io.github.belmantegu.raymanpc;

import android.app.AlertDialog;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.RectF;
import android.os.SystemClock;
import android.text.InputType;
import android.widget.EditText;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * The launcher's Online screens (GameMenu's "Online"), in the game's look like the Options screen: make a room and see
 * who joins (the device's name, their player number and character), find the rooms on the network (or type an
 * address), wait in someone's room; when the host starts, every phone opens the game already in the session
 * (NetLobby: the rooms; netplay_session.c: the game). The design is tools/netplay/online_mock.html.
 */
final class OnlineMenu {
    interface Ui { void hit(float x0, float y0, float x1, float y1, Runnable r); String t(String s); void back(); android.content.Context context(); }

    private static final int ORANGE = 0xFFF89018, WHITE = 0xFFF8F8F8, SHADOW = 0xFF200000, CREAM = 0xFFF8ECE0, DIM = 0xFFE8D8C0,
        YELLOW = 0xFFFFD040, DARK = 0xFF5A1408, FREE = 0xFF7A2A10;
    private static final String[] CHARS = {"Rayman", "Globox", "Teensy", "Teensy"};
    static final int MAIN = 0, HOST = 1, BROWSE = 2, JOINED = 3, STARTING = 4;

    private final MenuArt art;
    private final Ui ui;
    final NetLobby lobby;
    int screen = MAIN, sel;
    private long startAt;

    OnlineMenu(MenuArt art, Ui ui, NetLobby.Listener go) {
        this.art = art;
        this.ui = ui;
        this.lobby = new NetLobby(ui.context(), env -> { startAt = SystemClock.uptimeMillis(); screen = STARTING; go.go(env); });
    }

    /* ---- the textures placed so that their opaque part fills a box (as tools/launcher_mock.py's place) ---- */
    private final Map<Bitmap, int[]> opaque = new HashMap<>();
    private void place(Canvas c, String name, float x0, float y0, float x1, float y1) {
        Bitmap b = art.tex.get(name);
        if (b == null) return;
        int[] o = opaque.get(b);
        if (o == null) {
            int w = b.getWidth(), h = b.getHeight(), mx0 = w, my0 = h, mx1 = 0, my1 = 0;
            int[] px = new int[w * h];
            b.getPixels(px, 0, w, 0, 0, w, h);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
                if ((px[y * w + x] >>> 24) > 128) { mx0 = Math.min(mx0, x); my0 = Math.min(my0, y); mx1 = Math.max(mx1, x + 1); my1 = Math.max(my1, y + 1); }
            o = mx1 > mx0 ? new int[] {mx0, my0, mx1, my1} : new int[] {0, 0, w, h};
            opaque.put(b, o);
        }
        float sx = (x1 - x0) / (o[2] - o[0]), sy = (y1 - y0) / (o[3] - o[1]);
        art.image(c, b, x0 - o[0] * sx, y0 - o[1] * sy, b.getWidth() * sx, b.getHeight() * sy);
    }
    private void textLeft(Canvas c, String s, float scale, int col, float x, float y, int shadow) {
        art.text(c, s, scale, col, x + art.textWidth(s, scale) / 2, y, shadow);
    }
    /* a plank (Accept / Cancel's picture); the chosen one outlined in yellow in its own shape */
    private final Paint tint = new Paint(Paint.FILTER_BITMAP_FLAG);
    private void plank(Canvas c, String label, float cx, float cy, float w, float h, boolean on, float scale, int col, Runnable r) {
        Bitmap p = art.tex.get("settingsbackbut");
        if (on && p != null) {
            tint.setColorFilter(new PorterDuffColorFilter(YELLOW, PorterDuff.Mode.SRC_IN));
            c.drawBitmap(p, null, new RectF(cx - w / 2 - 14, cy - h / 2 - 12, cx + w / 2 + 14, cy + h / 2 + 12), tint);
        }
        if (p != null) art.image(c, p, cx - w / 2, cy - h / 2, w, h);
        art.text(c, label, on ? scale * 1.08f : scale, col != 0 ? col : on ? WHITE : ORANGE, cx, cy, SHADOW);
        if (r != null) ui.hit(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, r);
    }

    /* ---- the rows of each screen (for the pad and keys: up, down, ok) ---- */
    private final List<Runnable> rows = new ArrayList<>();

    void draw(Canvas c) {
        rows.clear();
        Paint dim = new Paint();
        dim.setColor(0x6B000000);
        art.image(c, art.bgMenu, 0, 0, MenuArt.W, MenuArt.H);
        c.drawRect(0, 0, MenuArt.W, MenuArt.H, dim);
        switch (screen) {
            case MAIN: main(c); break;
            case HOST: host(c); break;
            case BROWSE: browse(c); break;
            case JOINED: joined(c); break;
            default: starting(c); break;
        }
        String st = lobby.status;
        if (st != null && !st.isEmpty() && screen != STARTING) art.text(c, ui.t(st), 0.4f, YELLOW, screen == HOST ? 920 : 1170, 1030, SHADOW);
    }

    private void main(Canvas c) {
        art.text(c, ui.t("Online (beta)"), 0.95f, WHITE, 1170, 215, SHADOW);
        art.text(c, ui.t("Your name") + ": " + lobby.myName, 0.46f, CREAM, 1170, 312, SHADOW);
        art.text(c, ui.t("Up to 4 players, each with their own game"), 0.34f, DIM, 1170, 372, 0);
        String[] items = {"Make a room", "Join a room", "Back"};
        Runnable[] acts = {() -> { lobby.host(); go(HOST); }, () -> { lobby.browse(); go(BROWSE); }, ui::back};
        for (int i = 0; i < items.length; i++) {
            final int k = i;
            rows.add(acts[i]);
            plank(c, ui.t(items[i]), 1170, 520 + i * 150, 820, 118, i == sel, 0.56f, 0, () -> { sel = k; acts[k].run(); });
        }
    }

    /* the room: the Options screen's head and values panel, one row per player (number on a player tab, the device's
     * name in a field, yours lit, its character) */
    private void room(Canvas c, String title, boolean isHost) {
        place(c, "settingscontrolsbg1", 430, 150, 1410, 286);
        art.text(c, title, 0.6f, WHITE, 920, 222, SHADOW);
        place(c, "settingscontrolsbg3", 430, 310, 1410, 860);
        List<String> r;
        synchronized (lobby.roster) { r = new ArrayList<>(lobby.roster); }
        for (int i = 0; i < 4; i++) {
            float y = 400 + i * 112;
            String p = i < r.size() ? r.get(i) : null;
            boolean me = p != null && (isHost ? i == 0 : p.equals(lobby.myName));
            place(c, p != null ? "settingsplayerbutsel" : "settingsplayerbut", 478, y - 38, 590, y + 38);
            art.text(c, String.valueOf(i + 1), 0.5f, p != null ? WHITE : DARK, 534, y, p != null ? SHADOW : 0);
            place(c, me ? "settingscontrolbutsel" : "settingscontrolbut", 618, y - 34, 1362, y + 34);
            if (p != null) {
                textLeft(c, p + (i == 0 ? " (host)" : "") + (me && i > 0 ? " (" + ui.t("you") + ")" : ""), 0.38f, me ? WHITE : CREAM, 640, y, SHADOW);
                art.text(c, CHARS[i], 0.36f, DARK, 1290, y, 0);
            } else {
                boolean waiting = isHost && i == r.size();
                int a = waiting ? (int) (255 * (0.6 + 0.4 * Math.cos(SystemClock.uptimeMillis() / 1600.0 * 2 * Math.PI))) : 255;
                textLeft(c, ui.t(waiting ? "waiting..." : "free"), 0.34f, (a << 24) | (FREE & 0xFFFFFF), 640, y, 0);
            }
        }
    }
    private void side(Canvas c) { place(c, "settingssoundbg", 1480, 310, 2000, 640); }

    private void host(Canvas c) {
        room(c, ui.t("Your room"), true);
        side(c);
        art.text(c, ui.t("How to join"), 0.5f, WHITE, 1740, 372, SHADOW);
        art.text(c, ui.t("Same network: the room shows up"), 0.3f, CREAM, 1740, 440, 0);
        art.text(c, ui.t("by itself in Join a room"), 0.3f, CREAM, 1740, 478, 0);
        art.text(c, ui.t("Internet or VPN, by the IP:"), 0.3f, CREAM, 1740, 530, 0);
        art.text(c, NetLobby.localIp(), 0.46f, YELLOW, 1740, 586, SHADOW);
        boolean can = lobby.roster.size() >= 2;
        rows.add(lobby::start);
        rows.add(() -> { lobby.close(); go(MAIN); });
        plank(c, ui.t("Start"), 920, 940, 540, 104, sel == 0, 0.56f, can ? 0 : 0xFFA08070, () -> { sel = 0; lobby.start(); });
        plank(c, ui.t("Close the room"), 1740, 940, 480, 104, sel == 1, 0.5f, 0, () -> { sel = 1; lobby.close(); go(MAIN); });
        if (lobby.status.isEmpty())
            art.text(c, can ? lobby.roster.size() + " " + ui.t("players: Start when you like") : ui.t("Waiting for someone to join..."), 0.34f, can ? YELLOW : CREAM, 920, 1030, can ? SHADOW : 0);
    }

    private void browse(Canvas c) {
        art.text(c, ui.t("Join a room"), 0.8f, WHITE, 1170, 180, SHADOW);
        List<NetLobby.Room> rs;
        synchronized (lobby.rooms) { rs = new ArrayList<>(lobby.rooms); }
        List<String> labels = new ArrayList<>();
        List<Runnable> acts = new ArrayList<>();
        for (NetLobby.Room r : rs) {
            labels.add(ui.t("Room of") + " " + r.name + "   (" + r.count + "/4)");
            acts.add(() -> { lobby.join(r.addr, r.port, r.name); go(JOINED); });
        }
        labels.add(ui.t("Type the IP")); acts.add(this::typeIp);
        labels.add(ui.t("Back")); acts.add(() -> { lobby.close(); go(MAIN); });
        if (rs.isEmpty()) {
            int a = (int) (255 * (0.6 + 0.4 * Math.cos(SystemClock.uptimeMillis() / 1600.0 * 2 * Math.PI)));
            art.text(c, ui.t("Looking for rooms on your network..."), 0.4f, (a << 24) | (CREAM & 0xFFFFFF), 1170, 300, 0);
        }
        float step = Math.min(128, 640f / labels.size()), top = rs.isEmpty() ? 420 : 310;
        if (sel >= labels.size()) sel = labels.size() - 1;
        for (int i = 0; i < labels.size(); i++) {
            final int k = i;
            boolean room = i < rs.size();
            rows.add(acts.get(i));
            plank(c, labels.get(i), 1170, top + i * step, room ? 1180 : 760, Math.min(112, step - 14), i == sel, room ? 0.48f : 0.44f, 0, () -> { sel = k; acts.get(k).run(); });
        }
    }
    private void typeIp() {
        android.content.Context ctx = ui.context();
        EditText e = new EditText(ctx);
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        e.setHint("192.168.0.10");
        new AlertDialog.Builder(ctx).setTitle(ui.t("Host's IP")).setView(e)
            .setPositiveButton(ui.t("Join"), (d, w) -> {
                String ip = e.getText().toString().trim();
                if (!ip.isEmpty()) { lobby.join(ip, NetLobby.PORT, ip); go(JOINED); }
            })
            .setNegativeButton(ui.t("Back"), null).show();
    }

    private void joined(Canvas c) {
        if (!lobby.joined && !lobby.status.isEmpty() && !lobby.status.equals("Connecting...")) {   /* could not, or the room went */
            art.text(c, ui.t(lobby.status), 0.5f, YELLOW, 1170, 500, SHADOW);
            rows.add(() -> { lobby.browse(); go(BROWSE); });
            plank(c, ui.t("Back"), 1170, 700, 600, 110, true, 0.5f, 0, () -> { lobby.browse(); go(BROWSE); });
            return;
        }
        room(c, ui.t("Room of") + " " + lobby.roomHost, false);
        side(c);
        art.text(c, ui.t(lobby.joined ? "You are in!" : "Connecting..."), 0.5f, WHITE, 1740, 390, SHADOW);
        int a = (int) (255 * (0.6 + 0.4 * Math.cos(SystemClock.uptimeMillis() / 1600.0 * 2 * Math.PI)));
        art.text(c, ui.t("Waiting for the host"), 0.36f, (a << 24) | (CREAM & 0xFFFFFF), 1740, 470, 0);
        art.text(c, ui.t("to start the game"), 0.36f, CREAM, 1740, 515, 0);
        rows.add(() -> { lobby.close(); lobby.browse(); go(BROWSE); });
        plank(c, ui.t("Leave the room"), 1740, 940, 480, 104, true, 0.5f, 0, () -> { lobby.close(); lobby.browse(); go(BROWSE); });
    }

    private void starting(Canvas c) {
        long ms = SystemClock.uptimeMillis() - startAt;
        art.text(c, ms < 1200 ? ui.t("Everyone ready!") : ui.t("Here we go!"), 1.0f, WHITE, 1170, 470, SHADOW);
        art.text(c, ui.t("Every game starts together"), 0.46f, CREAM, 1170, 640, 0);
    }

    /* ---- moving ---- */
    private void go(int s) { screen = s; sel = 0; }
    /** a pad / key: "up", "down", "ok", "back"; false: not for this screen */
    void key(String k) {
        int n = rows.size();
        if (k.equals("down") && n > 0) sel = (sel + 1) % n;
        else if (k.equals("up") && n > 0) sel = (sel + n - 1) % n;
        else if (k.equals("ok") && sel < n) rows.get(sel).run();
        else if (k.equals("back")) {
            if (screen == MAIN) ui.back();
            else if (screen == STARTING) { }
            else { lobby.close(); go(MAIN); }
        }
    }
    void leave() { lobby.close(); screen = MAIN; sel = 0; }
}
