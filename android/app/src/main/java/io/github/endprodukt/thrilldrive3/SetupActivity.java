package io.github.endprodukt.thrilldrive3;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * The first screen. The game's files are made by the launcher on a PC (the folder "data" beside it) and are not part of
 * this app: they are copied into the app's own folder here, or over USB. Once they are there the game starts at once.
 */
public class SetupActivity extends Activity {
    private static final int PICK = 1;
    private static final String[] NEEDED = {"elf/td3.elf", "elf/iop/cri_adxi.irx", "elf/iop/korgivag.irx", "elf/iop/libsd.irx", "game"};

    private TextView text;
    private Button choose;
    private volatile boolean cancelled;
    private boolean copying;
    private long copied, shownAt;

    /** Files: thrilldrive3.ini, data/, fonts/, textures/ - as beside the program on a PC (native/start.cpp has the same rule). */
    private File root() {
        final File outside = getExternalFilesDir(null);
        return outside != null ? outside : getFilesDir();
    }

    /** Stands while a copy is going on: left behind, the copy was cut short and has to be done again (what is there is kept). */
    private File unfinished() {
        return new File(root(), "data/.copying");
    }

    private String missing() {
        if (unfinished().exists()) return "the rest of an interrupted copy";
        for (String name : NEEDED)
            if (!new File(root(), "data/" + name).exists()) return name;
        return null;
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        try {
            copyFonts();
        } catch (IOException e) {
            android.util.Log.w("td3", "fonts", e);
        }
        if (missing() == null) {
            play();
            return;
        }
        new File(root(), "data").mkdirs();
        final int pad = (int) (24 * getResources().getDisplayMetrics().density);
        final LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setGravity(Gravity.CENTER);
        page.setPadding(pad * 2, pad, pad * 2, pad);
        text = new TextView(this);
        text.setTextSize(17);
        choose = new Button(this);
        choose.setText("Choose the folder \"data\"");
        choose.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK));
        page.addView(text);
        page.addView(choose, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        setContentView(page);
        text.setText(explain());
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (text != null && !copying && missing() == null) play(); // copied over USB in the meantime
    }

    private String explain() {
        return "The game's files are not here yet (missing: " + missing() + ").\n\n"
            + "1. Set the game up once on a PC with the launcher of Thrill Drive 3 Recomp.\n"
            + "2. Copy its folder \"data\" to this device, for example into Downloads.\n"
            + "3. Choose that folder here. It is copied into the app; the copy in Downloads can go afterwards.\n\n"
            + "Or copy it over USB straight to\n" + new File(root(), "data") + "\n";
    }

    @Override
    protected void onActivityResult(int request, int result, Intent intent) {
        super.onActivityResult(request, result, intent);
        if (request != PICK || result != RESULT_OK || intent == null || intent.getData() == null || copying) return;
        final Uri tree = intent.getData();
        copying = true;
        copied = 0;
        choose.setEnabled(false);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new Thread(() -> {
            String problem = null;
            try {
                String from = DocumentsContract.getTreeDocumentId(tree);
                if (child(tree, from, "elf") == null) { // the folder above it is fine too
                    from = child(tree, from, "data");
                    if (from == null || child(tree, from, "elf") == null)
                        throw new IOException("this is not the folder \"data\" of the PC version (it has no \"elf\" in it)");
                }
                new File(root(), "data").mkdirs();
                new FileOutputStream(unfinished()).close();
                copyFolder(tree, from, new File(root(), "data"), true);
                if (!unfinished().delete()) throw new IOException("cannot delete " + unfinished());
            } catch (Exception e) {
                problem = e.getMessage() != null ? e.getMessage() : e.toString();
            }
            final String said = problem;
            runOnUiThread(() -> {
                copying = false;
                if (cancelled) return;
                choose.setEnabled(true);
                if (said == null && missing() == null) play();
                else text.setText((said != null ? "Copying failed: " + said + "\n\n" : "") + explain());
            });
        }, "copy").start();
    }

    private String child(Uri tree, String folder, String name) {
        try (Cursor c = list(tree, folder)) {
            while (c != null && c.moveToNext())
                if (name.equalsIgnoreCase(c.getString(1))) return c.getString(0);
        }
        return null;
    }

    private Cursor list(Uri tree, String folder) {
        return getContentResolver().query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder),
            new String[] {DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE, DocumentsContract.Document.COLUMN_SIZE}, null, null, null);
    }

    private void copyFolder(Uri tree, String folder, File to, boolean top) throws IOException {
        if (!to.isDirectory() && !to.mkdirs()) throw new IOException("cannot create " + to);
        final ContentResolver files = getContentResolver();
        try (Cursor c = list(tree, folder)) {
            if (c == null) throw new IOException("the folder cannot be read");
            while (c.moveToNext()) {
                if (cancelled) throw new IOException("stopped");
                final String id = c.getString(0), name = c.getString(1);
                if (name == null || name.contains("/") || name.equals("..") || name.equals(".")) continue;
                final File target = new File(to, name);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2))) {
                    // the PC's set-up tools are of no use here, and a game already begun here keeps its own progress
                    if (top && (name.equalsIgnoreCase("launcher") || name.equalsIgnoreCase("setup") || (name.equalsIgnoreCase("save") && target.exists()))) continue;
                    copyFolder(tree, id, target, false);
                    continue;
                }
                if (!c.isNull(3) && c.getLong(3) > 0 && target.length() == c.getLong(3)) continue; // from an attempt before
                final File part = new File(to, name + ".part");
                try (InputStream in = files.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, id)); OutputStream out = new FileOutputStream(part)) {
                    if (in == null) throw new IOException("cannot read " + name);
                    copy(in, out);
                }
                if (!part.renameTo(target)) throw new IOException("cannot write " + target);
            }
        }
    }

    private void copy(InputStream in, OutputStream out) throws IOException {
        final byte[] buffer = new byte[1 << 18];
        for (int n; (n = in.read(buffer)) > 0; ) {
            if (cancelled) throw new IOException("stopped");
            out.write(buffer, 0, n);
            copied += n;
            final long now = System.currentTimeMillis();
            if (text != null && now - shownAt > 300) {
                shownAt = now;
                final long mb = copied >> 20;
                runOnUiThread(() -> { if (copying) text.setText("Copying the game's files: " + mb + " MB"); });
            }
        }
    }

    private void copyFonts() throws IOException {
        final File fonts = new File(root(), "fonts");
        fonts.mkdirs();
        for (String name : getAssets().list("")) {
            if (!name.endsWith(".ttf")) continue;
            final File target = new File(fonts, name);
            if (target.length() > 0) continue;
            final File part = new File(fonts, name + ".part");
            try (InputStream in = getAssets().open(name); OutputStream out = new FileOutputStream(part)) {
                copy(in, out);
            }
            if (!part.renameTo(target)) throw new IOException("cannot write " + target);
        }
    }

    private void play() {
        startActivity(new Intent(this, GameActivity.class));
        finish();
    }

    @Override
    protected void onDestroy() {
        cancelled = true;
        super.onDestroy();
    }
}
