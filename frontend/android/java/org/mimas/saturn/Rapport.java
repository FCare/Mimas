package org.mimas.saturn;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.provider.MediaStore;
import android.widget.Toast;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * Ce qui reste d'une partie après un arrêt brutal, dans le dossier privé de l'application :
 *   en_cours.txt       écrit par EcranJeu avant tout code natif, effacé quand la partie se ferme bien ;
 *   demarre            300 images rendues ;
 *   mimas_journal.txt  étapes du cœur et signal fatal (journal_plantage.c) ;
 *   mimas_sortie.txt   messages de l'application et du cœur.
 */
final class Rapport {
    static final String[] TRACES = {"en_cours.txt", "demarre", "mimas_journal.txt", "mimas_sortie.txt"};
    String resume, texte;
    boolean auDemarrage;

    static File fichier(Context c, String nom) { return new File(c.getFilesDir(), nom); }
    static void effacerTraces(Context c) { for (String n : TRACES) fichier(c, n).delete(); }

    static String lire(File f, int max) {
        try {
            byte[] b = Files.readAllBytes(f.toPath());
            int d = Math.max(0, b.length - max);
            return new String(b, d, b.length - d, StandardCharsets.UTF_8);
        } catch (IOException e) { return ""; }
    }

    static void ecrire(File f, String s) {
        try (FileOutputStream o = new FileOutputStream(f)) {
            o.write(s.getBytes(StandardCharsets.UTF_8));
            o.getFD().sync();
        } catch (IOException e) { /* disque plein : pas de trace */ }
    }

    static String version(Context c) {
        try { return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName; } catch (Exception e) { return "?"; }
    }

    static String entete(Context c, String jeu, int mode) {
        return "Mimas " + version(c) + ", jeu : " + jeu + ", réglages " + mode + "\n" + Build.MANUFACTURER + " " + Build.MODEL + " (" + Build.DEVICE
            + "), Android " + Build.VERSION.RELEASE + ", " + Build.ID + ", " + String.join(" ", Build.SUPPORTED_ABIS)
            + "\nDébut : " + new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.ROOT).format(new Date()) + "\n";
    }

    /** Rapport de la partie précédente si elle s'est mal terminée, sinon null. À appeler quand le processus du jeu est mort. */
    static Rapport apresArret(Context c) {
        File enCours = fichier(c, "en_cours.txt");
        if (!enCours.exists()) return null;
        boolean demarre = fichier(c, "demarre").exists();
        ApplicationExitInfo fin = derniereFin(c, enCours.lastModified());
        int raison = fin == null ? -1 : fin.getReason();
        String journal = lire(fichier(c, "mimas_journal.txt"), 60000);
        // journal_plantage.c commence la ligne du signal par « CRASH »
        int p = journal.startsWith("CRASH ") ? 0 : journal.indexOf("\nCRASH ") + 1;
        boolean plante = p > 0 || raison == ApplicationExitInfo.REASON_CRASH || raison == ApplicationExitInfo.REASON_CRASH_NATIVE
            || raison == ApplicationExitInfo.REASON_ANR || raison == ApplicationExitInfo.REASON_INITIALIZATION_FAILURE;
        // Partie commencée puis fermée par Android ou d'un balayage : rien d'anormal.
        if (!plante && demarre) { effacerTraces(c); return null; }
        Rapport r = new Rapport();
        r.auDemarrage = !demarre;
        String etape = "";
        String[] lignes = journal.substring(0, p > 0 ? p : journal.length()).trim().split("\n");
        if (lignes.length > 0) etape = lignes[lignes.length - 1];
        String cause = p > 0 ? journal.substring(p).split("\n", 2)[0] : fin != null ? nomRaison(raison) : "arrêt sans explication";
        r.resume = cause + (etape.isEmpty() ? "" : "\nDernière étape : " + etape);
        StringBuilder s = new StringBuilder(lire(enCours, 4000));
        s.append("Démarrage ").append(demarre ? "réussi" : "non terminé").append("\n").append(r.resume).append("\n");
        if (fin != null) {
            s.append("\n== Android ==\n").append(nomRaison(raison)).append(", état ").append(fin.getStatus()).append(", mémoire ")
                .append(fin.getRss() / 1024).append(" Mo");
            if (fin.getDescription() != null) s.append(", ").append(fin.getDescription());
            s.append("\n").append(trace(fin));
        }
        r.texte = s + corps(c, journal);
        ecrire(fichier(c, "dernier_rapport.txt"), r.texte);
        ecrire(fichier(c, "dernier_resume.txt"), (r.auDemarrage ? "1" : "0") + r.resume);
        effacerTraces(c);
        return r;
    }

    /** Rapport déjà établi et pas encore écarté par l'utilisateur. */
    static Rapport garde(Context c) {
        String resume = lire(fichier(c, "dernier_resume.txt"), 4000);
        if (resume.isEmpty()) return null;
        Rapport r = new Rapport();
        r.auDemarrage = resume.charAt(0) == '1';
        r.resume = resume.substring(1);
        r.texte = lire(fichier(c, "dernier_rapport.txt"), 400000);
        return r;
    }
    static void oublier(Context c) { fichier(c, "dernier_resume.txt").delete(); }

    /** Pendant une partie : écran noir, image figée, lenteur. */
    static Rapport enDirect(Context c, String etat) {
        Rapport r = new Rapport();
        r.resume = "Rapport demandé pendant le jeu";
        r.texte = lire(fichier(c, "en_cours.txt"), 4000) + r.resume + "\n" + etat + "\n" + corps(c, lire(fichier(c, "mimas_journal.txt"), 60000));
        return r;
    }

    private static String corps(Context c, String journal) {
        return "\n== Étapes du cœur ==\n" + journal + "\n== Messages ==\n" + lire(fichier(c, "mimas_sortie.txt"), 60000)
            + "\n== Système ==\n" + logcat();
    }

    // Android ne montre à une application que ses propres lignes, pilote graphique compris.
    private static String logcat() {
        try {
            Process p = new ProcessBuilder("logcat", "-d", "-b", "main,system,crash", "-t", "300").redirectErrorStream(true).start();
            return new String(tout(p.getInputStream(), 80000), StandardCharsets.UTF_8);
        } catch (IOException e) { return ""; }
    }

    private static byte[] tout(InputStream i, int max) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] b = new byte[16384];
        for (int n; (n = i.read(b)) > 0 && o.size() < max; ) o.write(b, 0, n);
        i.close();
        return o.toByteArray();
    }

    private static ApplicationExitInfo derniereFin(Context c, long depuis) {
        if (Build.VERSION.SDK_INT < 30) return null;
        List<ApplicationExitInfo> l = c.getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 8);
        for (ApplicationExitInfo i : l) if (i.getProcessName().endsWith(":jeu") && i.getTimestamp() >= depuis) return i;
        return null;
    }

    private static String nomRaison(int r) {
        switch (r) {
            case ApplicationExitInfo.REASON_CRASH: return "exception Java";
            case ApplicationExitInfo.REASON_CRASH_NATIVE: return "plantage du code natif";
            case ApplicationExitInfo.REASON_ANR: return "application figée";
            case ApplicationExitInfo.REASON_LOW_MEMORY: return "mémoire insuffisante";
            case ApplicationExitInfo.REASON_SIGNALED: return "processus tué par un signal";
            case ApplicationExitInfo.REASON_USER_REQUESTED: return "fermé par l'utilisateur";
            case ApplicationExitInfo.REASON_EXIT_SELF: return "le processus s'est arrêté seul";
            default: return "raison Android " + r;
        }
    }

    /** Trace jointe par Android : texte (ANR), ou protobuf d'un plantage natif (Android 12 et plus). */
    private static String trace(ApplicationExitInfo i) {
        try (InputStream t = i.getTraceInputStream()) {
            if (t == null) return "";
            byte[] b = tout(t, 4000000);
            if (i.getReason() != ApplicationExitInfo.REASON_CRASH_NATIVE) return new String(b, 0, Math.min(b.length, 30000), StandardCharsets.UTF_8);
            return Tombe.texte(b);
        } catch (Exception e) { return "trace illisible : " + e + "\n"; }
    }

    /** Range le rapport dans Téléchargements et ouvre le partage d'Android. */
    void partager(Activity a) {
        ContentValues v = new ContentValues();
        v.put(MediaStore.Downloads.DISPLAY_NAME, "mimas-rapport-" + new SimpleDateFormat("MMdd-HHmmss", Locale.ROOT).format(new Date()) + ".txt");
        v.put(MediaStore.Downloads.MIME_TYPE, "text/plain");
        try {
            Uri u = a.getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
            try (OutputStream o = a.getContentResolver().openOutputStream(u)) { o.write(texte.getBytes(StandardCharsets.UTF_8)); }
            Intent i = new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_STREAM, u)
                .putExtra(Intent.EXTRA_SUBJECT, "Rapport Mimas").addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            i.setClipData(ClipData.newRawUri("rapport", u));
            a.startActivity(Intent.createChooser(i, "Partager le rapport"));
            Toast.makeText(a, "Rapport aussi enregistré dans Téléchargements", Toast.LENGTH_LONG).show();
        } catch (Exception e) {
            copier(a);
        }
    }

    void copier(Activity a) {
        // le presse-papiers passe par une transaction limitée à 1 Mo
        a.getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("Rapport Mimas", texte.substring(0, Math.min(texte.length(), 200000))));
        Toast.makeText(a, "Rapport copié", Toast.LENGTH_SHORT).show();
    }
}
