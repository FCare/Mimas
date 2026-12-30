package org.mimas.saturn;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.os.Process;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Locale;
import org.json.JSONException;
import org.json.JSONObject;

/** Le jeu, la manette tactile et le menu de pause. Tourne dans le processus « :jeu ». */
public final class EcranJeu extends Activity implements SurfaceHolder.Callback, Manche.Ecoute {
    private final Handler h = new Handler(Looper.getMainLooper());
    private Jeu jeu;
    private Manche manche;
    private TextView attente, vitesse, compteur;
    private LinearLayout menu;
    private Surface surface;
    private boolean lance, visible, menuOuvert, fermeture, cadenceDite;
    private int tactile, touches, axes;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        int mode = getIntent().getIntExtra("mode", 0);
        try { jeu = Jeu.lire(new JSONObject(getIntent().getStringExtra("jeu"))); } catch (JSONException | NullPointerException e) { finish(); return; }
        // Avant tout code natif : si ce fichier est encore là à l'accueil, la partie s'est mal terminée.
        Rapport.effacerTraces(this);
        Rapport.ecrire(Rapport.fichier(this, "en_cours.txt"), Rapport.entete(this, jeu.nom(), mode) + "Options : " + Options.lire(this) + "\n");

        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        FrameLayout f = new FrameLayout(this);
        f.setBackgroundColor(Color.BLACK);
        SurfaceView s = new SurfaceView(this);
        s.getHolder().addCallback(this);
        f.addView(s);
        manche = new Manche(this, this);
        f.addView(manche);
        compteur = new TextView(this);
        compteur.setTextColor(0xFFB8F0B8);
        compteur.setShadowLayer(4, 0, 0, Color.BLACK);
        compteur.setPadding(0, d(4), 0, 0);
        f.addView(compteur, new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.CENTER_HORIZONTAL));
        montrerCompteur();
        attente = new TextView(this);
        attente.setTextColor(0xFFD5D9E2);
        attente.setTextSize(16);
        attente.setGravity(Gravity.CENTER);
        attente.setText("Démarrage…\n" + jeu.titre());
        f.addView(attente, new FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
        f.addView(creerMenu(), new FrameLayout.LayoutParams(d(320), -2, Gravity.CENTER));
        setContentView(f);
        pleinEcran();
        new Thread(() -> demarrer(mode), "ouverture").start();
        h.post(this::suivre);
    }

    private int d(int x) { return Math.round(x * getResources().getDisplayMetrics().density); }

    @SuppressWarnings("deprecation")
    private void pleinEcran() {
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController c = getWindow().getInsetsController();
            if (c == null) return;
            c.hide(WindowInsets.Type.systemBars());
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }

    @Override public void onWindowFocusChanged(boolean oui) { super.onWindowFocusChanged(oui); if (oui) pleinEcran(); }

    /** Ouvre les fichiers (un nuage peut les télécharger ici), puis lance le fil d'émulation. */
    private void demarrer(int mode) {
        int n = jeu.uris.size();
        int[] fds = new int[n];
        try {
            for (int i = 0; i < n; ++i) fds[i] = ouvrir(jeu.uris.get(i), i);
        } catch (IOException | RuntimeException e) {
            h.post(() -> refuser("Impossible d'ouvrir le jeu. S'il a été déplacé ou effacé, choisis-le de nouveau.\n\n" + e.getMessage()));
            return;
        }
        h.post(() -> {
            if (fermeture) return;
            Options.appliquer(this);
            Natif.demarrer(getFilesDir().getPath(), jeu.nom(), jeu.noms.toArray(new String[0]), fds, mode);
            lance = true;
            if (surface != null) Natif.fenetre(surface);
            Natif.pause(menuOuvert || !visible);
        });
    }

    private int ouvrir(Uri u, int rang) throws IOException {
        ParcelFileDescriptor p = getContentResolver().openFileDescriptor(u, "r");
        if (p == null) throw new IOException("fichier absent");
        try {
            Os.lseek(p.getFileDescriptor(), 0, OsConstants.SEEK_END);
            return p.detachFd();
        } catch (ErrnoException e) {
            // Flux sans accès direct (certains nuages) : copie locale.
            h.post(() -> attente.setText("Copie du jeu…\n" + jeu.titre()));
            File f = new File(getCacheDir(), "disque" + rang);
            try (InputStream s = new ParcelFileDescriptor.AutoCloseInputStream(p); FileOutputStream o = new FileOutputStream(f)) {
                byte[] b = new byte[1 << 20];
                for (int n; (n = s.read(b)) > 0; ) o.write(b, 0, n);
            }
            return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY).detachFd();
        }
    }

    /** Quatre fois par seconde : première image, messages du jeu, refus. */
    private void suivre() {
        if (fermeture) return;
        if (lance) {
            String e = Natif.erreur(), m = Natif.message();
            if (e != null) { refuser(e); return; }
            if (m != null) Toast.makeText(this, m, Toast.LENGTH_SHORT).show();
            if (attente.getVisibility() == View.VISIBLE && Natif.images() > 0) attente.setVisibility(View.GONE);
            if (menuOuvert) vitesse.setText(etat());
            if (Natif.images() > 0) compteur.setText(String.format(Locale.FRENCH, "%.0f / %.0f", Natif.vitesse(), Natif.cadence()));
            // L'écran prend la fréquence du jeu s'il le peut (50 ou 60 images par seconde).
            if (!cadenceDite && Build.VERSION.SDK_INT >= 30 && Natif.cadence() > 0 && surface != null && surface.isValid()) {
                cadenceDite = true;
                surface.setFrameRate(Natif.cadence(), Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
            }
        }
        h.postDelayed(this::suivre, 250);
    }

    private void montrerCompteur() { compteur.setVisibility(Options.valeur(this, Options.VITESSE).equals("1") ? View.VISIBLE : View.GONE); }

    private String etat() {
        return Natif.images() == 0 ? "Aucune image pour l'instant" : String.format(Locale.FRENCH, "%.0f images par seconde sur %.0f (%.1f ms par image, dont %.1f de processeur)",
            Natif.vitesse(), Natif.cadence(), Natif.duree(), Natif.calcul());
    }

    private void refuser(String raison) {
        if (fermeture || isFinishing()) return;
        attente.setVisibility(View.GONE);
        Rapport r = Rapport.enDirect(this, raison);
        new AlertDialog.Builder(this).setTitle("Le jeu ne démarre pas").setMessage(raison).setCancelable(false)
            .setPositiveButton("Fermer", (x, y) -> quitter())
            .setNegativeButton("Envoyer le rapport", (x, y) -> { refuser(raison); r.envoyer(this, null); })
            .setNeutralButton("Partager le rapport", (x, y) -> { r.partager(this); refuser(raison); }).show();
    }

    // ---- Menu de pause ----

    private View creerMenu() {
        menu = new LinearLayout(this);
        menu.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable g = new GradientDrawable();
        g.setColor(0xF01B1E27);
        g.setCornerRadius(d(16));
        menu.setBackground(g);
        menu.setPadding(d(14), d(10), d(14), d(10));
        menu.setVisibility(View.GONE);
        menu.setClickable(true);
        vitesse = new TextView(this);
        vitesse.setTextColor(0xFF9AA3B5);
        vitesse.setGravity(Gravity.CENTER);
        menu.addView(vitesse);
        ligne("Reprendre", v -> fermerMenu());
        ligne("Sauvegarder la partie ici", v -> { if (lance) Natif.commande(Natif.SAUVER); fermerMenu(); });
        ligne("Recharger cette sauvegarde", v -> { if (lance) Natif.commande(Natif.CHARGER); fermerMenu(); });
        ligne("Options graphiques", v -> Options.montrer(this, () -> { if (lance) Options.appliquer(this); montrerCompteur(); }, null));
        ligne("Redémarrer la console", v -> { if (lance) Natif.commande(Natif.REDEMARRER); fermerMenu(); });
        ligne("Envoyer un rapport", v -> Rapport.enDirect(this, lance ? etat() : "pas encore lancé").envoyer(this, null));
        ligne("Partager un rapport", v -> Rapport.enDirect(this, lance ? etat() : "pas encore lancé").partager(this));
        ligne("Quitter le jeu", v -> quitter());
        return menu;
    }

    private void ligne(String t, View.OnClickListener l) {
        Button b = new Button(this, null, android.R.attr.borderlessButtonStyle);
        b.setText(t);
        b.setAllCaps(false);
        b.setTextSize(16);
        b.setTextColor(Color.WHITE);
        b.setOnClickListener(l);
        menu.addView(b, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, d(42)));
    }

    @Override public void menu() {
        menuOuvert = true;
        if (lance) { vitesse.setText(etat()); Natif.pause(true); }
        manche.setVisibility(View.GONE);
        menu.setVisibility(View.VISIBLE);
    }

    private void fermerMenu() {
        menuOuvert = false;
        menu.setVisibility(View.GONE);
        manche.setVisibility(View.VISIBLE);
        if (lance) Natif.pause(!visible);
    }

    @SuppressWarnings("deprecation")
    @Override public void onBackPressed() { if (menuOuvert) fermerMenu(); else menu(); }

    /** Ferme le jeu proprement (sauvegardes écrites), puis le processus : le cœur repart toujours de zéro. */
    private void quitter() {
        if (fermeture) return;
        fermeture = true;
        attente.setText("Fermeture…");
        attente.setVisibility(View.VISIBLE);
        menu.setVisibility(View.GONE);
        new Thread(() -> {
            // Un cœur figé garde ses traces : l'accueil montrera le rapport.
            boolean propre = !lance || Natif.arreter(6000);
            if (propre) Rapport.effacerTraces(this);
            h.post(() -> { finish(); h.postDelayed(() -> Process.killProcess(Process.myPid()), 300); });
        }).start();
    }

    // ---- Fenêtre et cycle de vie ----

    @Override public void surfaceCreated(SurfaceHolder s) { surface = s.getSurface(); cadenceDite = false; if (lance) Natif.fenetre(surface); }
    @Override public void surfaceChanged(SurfaceHolder s, int format, int w, int hh) { if (lance) Natif.tailleChangee(); }
    @Override public void surfaceDestroyed(SurfaceHolder s) { surface = null; if (lance) Natif.fenetre(null); }

    @Override protected void onResume() { super.onResume(); visible = true; if (lance) Natif.pause(menuOuvert); }

    @Override protected void onPause() {
        super.onPause();
        visible = false;
        if (manche != null) manche.relacher();
        touches = axes = 0;
        if (lance) { envoyer(); Natif.pause(true); }
    }

    @Override protected void onDestroy() { super.onDestroy(); if (!fermeture && isFinishing()) { fermeture = true; if (lance) Natif.arreter(3000); Rapport.effacerTraces(this); Process.killProcess(Process.myPid()); } }

    // ---- Manettes ----

    private void envoyer() { if (lance) Natif.boutons(tactile | touches | axes); }
    @Override public void boutons(int m) { tactile = m; envoyer(); }

    private static int bouton(int k) {
        switch (k) {
            case KeyEvent.KEYCODE_BUTTON_A: return Manche.A;
            case KeyEvent.KEYCODE_BUTTON_B: return Manche.B;
            case KeyEvent.KEYCODE_BUTTON_R1: return Manche.C;
            case KeyEvent.KEYCODE_BUTTON_X: return Manche.X;
            case KeyEvent.KEYCODE_BUTTON_Y: return Manche.Y;
            case KeyEvent.KEYCODE_BUTTON_L1: return Manche.Z;
            case KeyEvent.KEYCODE_BUTTON_L2: return Manche.L;
            case KeyEvent.KEYCODE_BUTTON_R2: return Manche.R;
            case KeyEvent.KEYCODE_BUTTON_START: return Manche.START;
            case KeyEvent.KEYCODE_DPAD_UP: return Manche.HAUT;
            case KeyEvent.KEYCODE_DPAD_DOWN: return Manche.BAS;
            case KeyEvent.KEYCODE_DPAD_LEFT: return Manche.GAUCHE;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return Manche.DROITE;
            default: return 0;
        }
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        int k = e.getKeyCode();
        if ((k == KeyEvent.KEYCODE_BUTTON_SELECT || k == KeyEvent.KEYCODE_BUTTON_MODE) && e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) {
            onBackPressed();
            return true;
        }
        int b = menuOuvert ? 0 : bouton(k);
        if (b == 0) return super.dispatchKeyEvent(e);
        touches = e.getAction() == KeyEvent.ACTION_DOWN ? touches | b : touches & ~b;
        manche.setVisibility(View.INVISIBLE);   // une vraie manette sert : l'écran reste libre jusqu'au prochain toucher
        envoyer();
        return true;
    }

    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        if (!menuOuvert && !fermeture && manche != null && manche.getVisibility() != View.VISIBLE) manche.setVisibility(View.VISIBLE);
        return super.dispatchTouchEvent(e);
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (menuOuvert || !e.isFromSource(InputDevice.SOURCE_JOYSTICK) || e.getActionMasked() != MotionEvent.ACTION_MOVE) return super.dispatchGenericMotionEvent(e);
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X) + e.getAxisValue(MotionEvent.AXIS_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y) + e.getAxisValue(MotionEvent.AXIS_Y);
        axes = (x < -0.5f ? Manche.GAUCHE : x > 0.5f ? Manche.DROITE : 0) | (y < -0.5f ? Manche.HAUT : y > 0.5f ? Manche.BAS : 0)
            | (Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)) > 0.5f ? Manche.L : 0)
            | (Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS)) > 0.5f ? Manche.R : 0);
        envoyer();
        return true;
    }
}
