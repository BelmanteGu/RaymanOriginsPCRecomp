package io.github.belmantegu.raymanpc;

import android.content.Context;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.provider.Settings;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.text.Normalizer;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * The online rooms (the same protocol as the PC's F2 menu, runtime/src/netplay_menu.c): the host listens on TCP 7777
 * and says so every second (UDP broadcast "RONL1 <id> <port> <players> <name>" to port 7778); who joins sends
 * "JOIN <name>", the host sends everyone "ROSTER <n>\t<name>...", and at the start "GO <n> <slot> <names>". Then every
 * game starts already in the session (USF_NET for the native side: netplay_session.c), as the env lines given to
 * Listener.go. Everything on threads of its own; OnlineMenu draws the state.
 * Names: the device's (Settings "device_name", else the model), in what the game's font and the native banner write.
 */
final class NetLobby {
    static final int PORT = 7777, BEACON = 7778, MAXP = 4;

    interface Listener { void go(String[] env); }

    static final class Room { String name, addr; int port, count; long id, seen; }

    final List<String> roster = Collections.synchronizedList(new ArrayList<>());
    final List<Room> rooms = Collections.synchronizedList(new ArrayList<>());
    volatile String status = "";
    volatile boolean hosting, joined;
    volatile String roomHost = "";
    final String myName;

    private final Context ctx;
    private final Listener listener;
    private volatile boolean running;
    private ServerSocket server;
    private DatagramSocket beacon, listen;
    private final Socket[] peers = new Socket[MAXP];
    private final String[] peerName = new String[MAXP];
    private Socket lob;
    private WifiManager.MulticastLock lock;

    NetLobby(Context c, Listener l) {
        ctx = c.getApplicationContext();
        listener = l;
        String n = null;
        try { n = Settings.Global.getString(c.getContentResolver(), "device_name"); } catch (Exception ignored) {}
        if (n == null || n.isEmpty()) n = Build.MODEL;
        myName = clean(n);
    }

    /** what the game's font and the native 5x7 banner can both write: letters without accents, digits, . - space */
    static String clean(String s) {
        String a = Normalizer.normalize(s == null ? "" : s, Normalizer.Form.NFD).replaceAll("\\p{M}", "").toUpperCase();
        StringBuilder b = new StringBuilder();
        for (char ch : a.toCharArray()) {
            if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == ' ') b.append(ch);
            else if (ch == '_' || ch == '\'') b.append('-');
            if (b.length() >= 15) break;
        }
        String r = b.toString().trim();
        return r.isEmpty() ? "PLAYER" : r;
    }

    static String localIp() {
        try {
            for (NetworkInterface ni : Collections.list(NetworkInterface.getNetworkInterfaces()))
                for (InetAddress a : Collections.list(ni.getInetAddresses()))
                    if (a instanceof Inet4Address && !a.isLoopbackAddress()) return a.getHostAddress();
        } catch (Exception ignored) {}
        return "?";
    }

    /* ---- closing whatever is open ---- */
    synchronized void close() {
        running = false;
        hosting = joined = false;
        for (int i = 0; i < MAXP; i++) { quiet(peers[i], "BYE\n"); peers[i] = null; peerName[i] = null; }
        quiet(lob, "BYE\n"); lob = null;
        try { if (server != null) server.close(); } catch (Exception ignored) {}
        if (beacon != null) beacon.close();
        if (listen != null) listen.close();
        server = null; beacon = null; listen = null;
        if (lock != null && lock.isHeld()) lock.release();
        roster.clear(); rooms.clear();
    }
    private static void quiet(Socket s, String bye) {
        if (s == null) return;
        try { s.getOutputStream().write(bye.getBytes(StandardCharsets.UTF_8)); } catch (Exception ignored) {}
        try { s.close(); } catch (Exception ignored) {}
    }
    private static void say(Socket s, String m) {
        if (s == null) return;
        try { OutputStream o = s.getOutputStream(); synchronized (s) { o.write(m.getBytes(StandardCharsets.UTF_8)); o.flush(); } } catch (Exception ignored) {}
    }

    /* ---- the host's room ---- */
    void host() {
        close();
        running = true; hosting = true; status = "";
        roster.add(myName);
        final long id = System.nanoTime() ^ android.os.Process.myPid();
        new Thread(() -> {
            try {
                server = new ServerSocket();
                server.setReuseAddress(true);
                server.bind(new InetSocketAddress(PORT));
                server.setSoTimeout(250);
                beacon = new DatagramSocket();
                beacon.setBroadcast(true);
            } catch (Exception e) { status = "Port 7777 in use"; hosting = false; return; }
            long last = 0;
            while (running && hosting) {
                long now = System.currentTimeMillis();
                if (now - last >= 1000) { last = now; sendBeacon(id); }
                try {
                    Socket s = server.accept();
                    s.setTcpNoDelay(true);
                    int slot = -1;
                    synchronized (this) { for (int i = 1; i < MAXP; i++) if (peers[i] == null) { slot = i; break; } if (slot > 0) peers[slot] = s; }
                    if (slot < 0) { quiet(s, "FULL\n"); continue; }
                    final int k = slot;
                    new Thread(() -> readPeer(k, s), "lobby-peer").start();
                } catch (java.net.SocketTimeoutException ignored) {
                } catch (Exception e) { if (running) status = "Room closed"; break; }
            }
        }, "lobby-host").start();
    }
    private void sendBeacon(long id) {
        byte[] m = ("RONL1 " + (id & 0x7FFFFFFFL) + " " + PORT + " " + roster.size() + " " + myName).getBytes(StandardCharsets.UTF_8);
        List<InetAddress> to = new ArrayList<>();
        try { to.add(InetAddress.getByName("255.255.255.255")); to.add(InetAddress.getByName("127.0.0.1")); } catch (Exception ignored) {}
        try {
            for (NetworkInterface ni : Collections.list(NetworkInterface.getNetworkInterfaces()))
                for (InterfaceAddress ia : ni.getInterfaceAddresses())
                    if (ia.getBroadcast() != null) to.add(ia.getBroadcast());
        } catch (Exception ignored) {}
        for (InetAddress a : to) try { beacon.send(new DatagramPacket(m, m.length, a, BEACON)); } catch (Exception ignored) {}
    }
    private void readPeer(int k, Socket s) {
        try (BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream(), StandardCharsets.UTF_8))) {
            String l;
            while ((l = in.readLine()) != null) if (l.startsWith("JOIN ")) { peerName[k] = clean(l.substring(5)); rosterChanged(); }
        } catch (Exception ignored) {}
        synchronized (this) { if (peers[k] == s) { peers[k] = null; peerName[k] = null; } }
        rosterChanged();
    }
    private void rosterChanged() {
        if (!hosting) return;
        List<String> r = new ArrayList<>();
        r.add(myName);
        synchronized (this) { for (int i = 1; i < MAXP; i++) if (peers[i] != null && peerName[i] != null) r.add(peerName[i]); }
        synchronized (roster) { roster.clear(); roster.addAll(r); }
        StringBuilder m = new StringBuilder("ROSTER " + r.size());
        for (String n : r) m.append('\t').append(n);
        m.append('\n');
        synchronized (this) { for (int i = 1; i < MAXP; i++) say(peers[i], m.toString()); }
    }
    /** the host starts: everyone gets their player number, and every game starts again in the session */
    void start() {
        List<String> r;
        synchronized (roster) { r = new ArrayList<>(roster); }
        if (r.size() < 2) { status = "Wait for someone to join"; return; }
        final String names = String.join(",", r);
        new Thread(() -> {
            int idx = 1;
            synchronized (this) {
                for (int i = 1; i < MAXP; i++)
                    if (peers[i] != null && peerName[i] != null) say(peers[i], "GO " + r.size() + " " + (idx++) + " " + names + "\n");
            }
            try { Thread.sleep(250); } catch (InterruptedException ignored) {}
            close();
            /* the input delay: the native side measures the round trip (at least 3 frames: a phone's Wi-Fi hiccups) */
            listener.go(new String[] {"USF_NET=host:" + PORT, "USF_NET_PLAYERS=" + r.size(), "USF_NET_NAMES=" + names, "USF_NET_DELAY_MIN=3"});
        }, "lobby-start").start();
    }

    /* ---- finding rooms, joining one ---- */
    void browse() {
        close();
        running = true; status = "";
        try {
            WifiManager wm = (WifiManager) ctx.getSystemService(Context.WIFI_SERVICE);
            if (wm != null) { lock = wm.createMulticastLock("rayman-online"); lock.setReferenceCounted(false); lock.acquire(); }
        } catch (Exception ignored) {}
        new Thread(() -> {
            try {
                listen = new DatagramSocket(null);
                listen.setReuseAddress(true);
                listen.setBroadcast(true);
                listen.bind(new InetSocketAddress(BEACON));
                listen.setSoTimeout(500);
            } catch (Exception e) { status = "Cannot look for rooms"; return; }
            byte[] buf = new byte[256];
            while (running && listen != null && !listen.isClosed()) {
                try {
                    DatagramPacket p = new DatagramPacket(buf, buf.length);
                    listen.receive(p);
                    String[] w = new String(p.getData(), 0, p.getLength(), StandardCharsets.UTF_8).split(" ", 5);
                    if (w.length < 5 || !w[0].equals("RONL1")) continue;
                    long id = Long.parseLong(w[1]);
                    String addr = p.getAddress().getHostAddress();
                    synchronized (rooms) {
                        Room r = null;
                        for (Room x : rooms) if (x.id == id) r = x;
                        if (r == null) { r = new Room(); r.id = id; r.addr = addr; rooms.add(r); }
                        else if (r.addr.equals("127.0.0.1") && !addr.equals("127.0.0.1")) r.addr = addr;
                        r.port = Integer.parseInt(w[2]); r.count = Integer.parseInt(w[3]); r.name = clean(w[4]);
                        r.seen = System.currentTimeMillis();
                    }
                } catch (java.net.SocketTimeoutException ignored) {
                } catch (Exception e) { if (!running) break; }
                long now = System.currentTimeMillis();
                synchronized (rooms) { rooms.removeIf(r -> now - r.seen > 3000); }
            }
        }, "lobby-browse").start();
    }
    void join(String addr, int port, String hostName) {
        close();
        running = true; status = "Connecting..."; roomHost = hostName == null ? addr : hostName;
        new Thread(() -> {
            Socket s = new Socket();
            try {
                s.connect(new InetSocketAddress(addr, port), 4000);
                s.setTcpNoDelay(true);
            } catch (Exception e) { status = "Could not connect"; try { s.close(); } catch (Exception ignored) {} return; }
            lob = s; joined = true; status = "";
            say(s, "JOIN " + myName + "\n");
            try (BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream(), StandardCharsets.UTF_8))) {
                String l;
                while ((l = in.readLine()) != null) {
                    if (l.startsWith("ROSTER ")) {
                        String[] p = l.split("\t");
                        synchronized (roster) { roster.clear(); for (int i = 1; i < p.length && roster.size() < MAXP; i++) roster.add(clean(p[i])); }
                        if (!roster.isEmpty()) roomHost = roster.get(0);
                    } else if (l.equals("FULL")) { status = "The room is full"; break; }
                    else if (l.equals("BYE")) { status = "The host closed the room"; break; }
                    else if (l.startsWith("GO ")) {
                        String[] p = l.split(" ", 4);
                        String names = p.length > 3 ? p[3] : "";
                        try { Thread.sleep(300); } catch (InterruptedException ignored) {}   /* the host closes its room first */
                        close();
                        listener.go(new String[] {"USF_NET=join:" + addr + ":" + PORT, "USF_NET_SLOT=" + p[2], "USF_NET_NAMES=" + names});
                        return;
                    }
                }
                if (status.isEmpty()) status = "The host closed the room";
            } catch (Exception e) { if (running && status.isEmpty()) status = "The host closed the room"; }
            joined = false;
            try { s.close(); } catch (Exception ignored) {}
        }, "lobby-join").start();
    }
}
