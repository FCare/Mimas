package org.mimas.saturn;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.json.JSONArray;
import org.json.JSONException;

/** Accueil : BIOS une fois, puis les jeux. Après un plantage, le rapport d'abord. */
public final class Accueil extends Activity {
    private static final int BIOS = 1, JEU = 2, ROM_MPEG = 3, TAILLE_ROM = 512 * 1024, MAX_JEUX = 4;
    private final Handler h = new Handler(Looper.getMainLooper());
    private SharedPreferences p;
    private LinearLayout page;
    private float dp;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        dp = getResources().getDisplayMetrics().density;
        p = getSharedPreferences("mimas", MODE_PRIVATE);
        ScrollView s = new ScrollView(this);
        s.setFillViewport(true);
        s.setClipToPadding(false);
        LinearLayout centre = new LinearLayout(this);
        centre.setGravity(Gravity.CENTER_HORIZONTAL);
        page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        int m = d(24);
        page.setPadding(m, m, m, m);
        int largeur = Math.min(getResources().getDisplayMetrics().widthPixels, d(560));
        centre.addView(page, new LinearLayout.LayoutParams(largeur, ViewGroup.LayoutParams.WRAP_CONTENT));
        s.addView(centre);
        s.setOnApplyWindowInsetsListener((v, i) -> {
            v.setPadding(i.getSystemWindowInsetLeft(), i.getSystemWindowInsetTop(), i.getSystemWindowInsetRight(), i.getSystemWindowInsetBottom());
            return i;
        });
        setContentView(s);
    }

    @Override protected void onResume() { super.onResume(); verifier(0); }
    @Override protected void onPause() { super.onPause(); h.removeCallbacksAndMessages(null); }

    private boolean partieVivante() {
        List<ActivityManager.RunningAppProcessInfo> l = getSystemService(ActivityManager.class).getRunningAppProcesses();
        if (l != null) for (ActivityManager.RunningAppProcessInfo i : l) if (i.processName.endsWith(":jeu")) return true;
        return false;
    }

    /** Le processus du jeu met un instant à disparaître, et Android à noter pourquoi. */
    private void verifier(int essai) {
        boolean trace = Rapport.fichier(this, "en_cours.txt").exists();
        if (trace && (essai < 2 || (partieVivante() && essai < 20))) {
            dessiner(null);
            h.postDelayed(() -> verifier(essai + 1), 400);
            return;
        }
        Rapport r = trace ? Rapport.apresArret(this) : null;
        dessiner(r != null ? r : Rapport.garde(this));
    }

    private int d(int x) { return Math.round(x * dp); }

    private TextView texte(String t, int taille, int couleur) {
        TextView v = new TextView(this);
        v.setText(t);
        v.setTextSize(taille);
        v.setTextColor(couleur);
        page.addView(v);
        return v;
    }

    private Button bouton(String t, boolean fort, View.OnClickListener l) {
        Button v = new Button(this);
        v.setText(t);
        v.setAllCaps(false);
        v.setTextSize(fort ? 18 : 16);
        v.setTextColor(Color.WHITE);
        v.setSingleLine();
        v.setEllipsize(TextUtils.TruncateAt.END);
        GradientDrawable f = new GradientDrawable();
        f.setCornerRadius(d(12));
        f.setColor(fort ? 0xFF3565D8 : 0xFF2A2E39);
        v.setBackground(new android.graphics.drawable.RippleDrawable(android.content.res.ColorStateList.valueOf(0x40FFFFFF), f, null));
        v.setStateListAnimator(null);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, d(fort ? 60 : 52));
        lp.topMargin = d(12);
        v.setLayoutParams(lp);
        v.setOnClickListener(l);
        page.addView(v);
        return v;
    }

    private File bios() { return new File(getFilesDir(), "system/saturn_bios.bin"); }

    private void dessiner(Rapport r) {
        page.removeAllViews();
        texte("Mimas", 32, Color.WHITE).setTypeface(Typeface.DEFAULT_BOLD);
        texte("Sega Saturn", 15, 0xFF9AA3B5);
        List<Jeu> jeux = jeux();
        if (r != null) {
            texte(r.auDemarrage ? "Le jeu s'est arrêté au démarrage" : "Le jeu s'est arrêté", 20, 0xFFFFB4A8).setPadding(0, d(20), 0, d(6));
            TextView t = texte(r.resume, 13, 0xFFD5D9E2);
            t.setTypeface(Typeface.MONOSPACE);
            t.setTextIsSelectable(true);
            bouton("Envoyer le rapport", true, v -> r.envoyer(this, () -> { ((Button) v).setText("Rapport envoyé"); v.setEnabled(false); }));
            bouton("Partager le rapport", false, v -> r.partager(this));
            bouton("Copier le rapport", false, v -> r.copier(this));
            int suivant = Math.min(p.getInt("mode", 0) + 1, 2);
            if (!jeux.isEmpty()) {
                if (r.auDemarrage)
                    bouton(suivant == 1 ? "Réessayer, graphismes prudents" : "Réessayer, tout en prudent (lent)", false, v -> { p.edit().putInt("mode", suivant).commit(); lancer(jeux.get(0)); });
                bouton("Réessayer sans rien changer", false, v -> lancer(jeux.get(0)));
            }
            bouton("Fermer", false, v -> { Rapport.oublier(this); dessiner(null); });
            return;
        }
        if (!bios().exists()) {
            texte("Pour commencer, choisis le BIOS de la Saturn : un fichier de 512 Ko, zip accepté.", 16, 0xFFD5D9E2).setPadding(0, d(24), 0, d(4));
            bouton("Choisir le BIOS", true, v -> choisir(BIOS));
        } else {
            for (int i = 0; i < jeux.size(); ++i) {
                Jeu j = jeux.get(i);
                if (i == 1) texte("Autres jeux", 14, 0xFF9AA3B5).setPadding(0, d(20), 0, 0);
                bouton((i == 0 ? "▶  " : "") + j.titre(), i == 0, v -> lancer(j)).setOnLongClickListener(v -> { retirer(j); return true; });
            }
            if (jeux.isEmpty()) texte("Choisis un jeu : zip, chd, ou le .cue avec tous ses .bin.", 16, 0xFFD5D9E2).setPadding(0, d(24), 0, d(4));
            bouton("Choisir un jeu", jeux.isEmpty(), v -> choisir(JEU));
            bouton("Options", false, v -> options());
            bouton("Changer de BIOS", false, v -> choisir(BIOS));
        }
        if (p.getInt("mode", 0) > 0)
            bouton("Réglages prudents actifs : revenir aux normaux", false, v -> { p.edit().putInt("mode", 0).commit(); dessiner(null); });
        texte("Version " + Rapport.version(this) + ", téléphone " + Rapport.telephone(this), 12, 0xFF6C7486).setPadding(0, d(20), 0, 0);
    }

    private void choisir(int quoi) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
            .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, quoi == JEU);
        startActivityForResult(i, quoi);
    }

    @Override protected void onActivityResult(int quoi, int res, Intent i) {
        if (res != RESULT_OK || i == null) return;
        if ((quoi == BIOS || quoi == ROM_MPEG) && i.getData() != null) {
            Uri u = i.getData();
            new Thread(() -> {
                String e = copierRom(u, quoi == BIOS ? bios() : Options.romMpeg(this), quoi == BIOS ? "un BIOS Saturn" : "la ROM de la carte MPEG");
                runOnUiThread(() -> {
                    if (e != null) { dire(e); return; }
                    if (quoi == BIOS) { dessiner(null); return; }
                    // Une ROM sans carte ne servirait à rien.
                    if (Options.valeur(this, Options.CARTE_MPEG).equals("disabled")) Options.poser(this, Options.CARTE_MPEG, "enabled");
                    options();
                });
            }).start();
        } else if (quoi == JEU) {
            Jeu j = Jeu.depuis(this, i);
            if (j.uris.isEmpty()) return;
            String e = j.refus();
            if (e != null) { dire(e); return; }
            for (Uri u : j.uris)
                try { getContentResolver().takePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION); } catch (SecurityException x) { /* valable cette fois seulement */ }
            lancer(j);
        }
    }

    private void options() { Options.montrer(this, () -> {}, () -> choisir(ROM_MPEG)); }

    private void dire(String t) { new AlertDialog.Builder(this).setMessage(t).setPositiveButton("OK", null).show(); }

    /** Copie une ROM de 512 Ko (BIOS, carte MPEG) dans le dossier du cœur. Rend la raison d'un refus, ou null. */
    private String copierRom(Uri u, File f, String quoi) {
        byte[] b = null;
        try (InputStream s = getContentResolver().openInputStream(u)) {
            b = auPlus(s);
        } catch (IOException | RuntimeException e) { return "Fichier illisible : " + e.getMessage(); }
        if (b == null || b.length != TAILLE_ROM) {   // pas une ROM brute : peut-être dans un zip
            b = null;
            try (ZipInputStream z = new ZipInputStream(getContentResolver().openInputStream(u))) {
                for (ZipEntry e; b == null && (e = z.getNextEntry()) != null; ) {
                    byte[] x = auPlus(z);
                    if (x != null && x.length == TAILLE_ROM) b = x;
                }
            } catch (IOException | RuntimeException e) { /* pas un zip */ }
        }
        if (b == null) return "Ce n'est pas " + quoi + ".\nLe fichier doit faire exactement 512 Ko (524 288 octets).";
        File t = new File(f.getPath() + ".tmp");
        f.getParentFile().mkdirs();
        try (FileOutputStream o = new FileOutputStream(t)) { o.write(b); } catch (IOException e) { return "Copie impossible : " + e.getMessage(); }
        return t.renameTo(f) ? null : "Copie impossible";
    }

    /** Contenu d'un flux, ou null au-delà de la taille d'une ROM. */
    private static byte[] auPlus(InputStream s) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] b = new byte[65536];
        for (int n; (n = s.read(b)) > 0; ) { o.write(b, 0, n); if (o.size() > TAILLE_ROM) return null; }
        return o.toByteArray();
    }

    /** Les derniers jeux lancés, du plus récent au plus ancien ; un fichier téléchargé de nouveau remplace le précédent. */
    private List<Jeu> jeux() {
        List<Jeu> l = new ArrayList<>();
        try {
            JSONArray a = new JSONArray(p.getString("jeux", "[]"));
            for (int i = 0; i < a.length() && l.size() < MAX_JEUX; ++i) {
                Jeu j = Jeu.lire(a.getJSONObject(i));
                if (l.stream().noneMatch(j::memeJeu)) l.add(j);
            }
        } catch (JSONException e) { /* liste perdue */ }
        return l;
    }

    private void garder(List<Jeu> l) {
        JSONArray a = new JSONArray();
        try { for (Jeu j : l) if (a.length() < MAX_JEUX) a.put(j.json()); } catch (JSONException e) { return; }
        p.edit().putString("jeux", a.toString()).commit();
    }

    private void retirer(Jeu j) {
        new AlertDialog.Builder(this).setMessage("Retirer « " + j.titre() + " » de la liste ?\nLe fichier et les sauvegardes restent.")
            .setPositiveButton("Retirer", (x, y) -> { List<Jeu> l = jeux(); l.removeIf(k -> k.uris.equals(j.uris)); garder(l); dessiner(null); })
            .setNegativeButton("Annuler", null).show();
    }

    private void lancer(Jeu j) {
        if (partieVivante()) { Toast.makeText(this, "Le jeu précédent se ferme, réessaie dans un instant", Toast.LENGTH_SHORT).show(); return; }
        List<Jeu> l = jeux();
        l.removeIf(j::memeJeu);
        l.add(0, j);
        garder(l);
        Rapport.oublier(this);
        try {
            Intent i = new Intent(this, EcranJeu.class).putExtra("jeu", j.json().toString()).putExtra("mode", p.getInt("mode", 0));
            startActivity(i);
        } catch (JSONException e) { dire("Jeu illisible"); }
    }
}
