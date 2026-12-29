package org.mimas.saturn;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Un jeu choisi : un fichier (zip, chd, iso), ou un .cue avec ses pistes. */
final class Jeu {
    // Du fichier qui décrit le disque à celui qui n'en est qu'une piste.
    private static final String[] TYPES = {"m3u", "cue", "ccd", "mds", "chd", "zip", "iso"};
    final List<Uri> uris = new ArrayList<>();
    final List<String> noms = new ArrayList<>();
    int principal = -1;

    static String extension(String nom) {
        int p = nom.lastIndexOf('.');
        return p < 0 ? "" : nom.substring(p + 1).toLowerCase(Locale.ROOT);
    }

    static String nomDe(ContentResolver r, Uri u) {
        try (Cursor c = r.query(u, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0).replace('/', '_');
        } catch (RuntimeException e) { /* fournisseur sans nom */ }
        String s = u.getLastPathSegment();
        return s == null ? "jeu" : s.substring(s.lastIndexOf('/') + 1);
    }

    static Jeu depuis(Context c, Intent i) {
        Jeu j = new Jeu();
        if (i.getClipData() != null)
            for (int k = 0; k < i.getClipData().getItemCount(); ++k) j.uris.add(i.getClipData().getItemAt(k).getUri());
        else if (i.getData() != null) j.uris.add(i.getData());
        for (Uri u : j.uris) j.noms.add(nomDe(c.getContentResolver(), u));
        for (String t : TYPES)
            for (int k = 0; k < j.noms.size() && j.principal < 0; ++k) if (extension(j.noms.get(k)).equals(t)) j.principal = k;
        return j;
    }

    /** Raison pour laquelle cette sélection ne peut pas être un jeu, ou null. */
    String refus() {
        if (principal < 0) {
            for (String n : noms)
                if (extension(n).equals("bin") || extension(n).equals("img")) return "Il manque le fichier .cue.\nSélectionne le .cue et tous ses .bin ensemble (appui long sur chacun), ou un seul .zip.";
            return "Ce fichier n'est pas un jeu Saturn reconnu.\nFormats acceptés : zip, chd, cue avec ses bin, iso.";
        }
        String e = extension(nom());
        if ((e.equals("cue") || e.equals("ccd") || e.equals("mds") || e.equals("m3u")) && noms.size() == 1)
            return "Ce ." + e + " ne contient pas le jeu.\nSélectionne-le avec tous ses autres fichiers (appui long sur chacun), ou un seul .zip.";
        return null;
    }

    /** Mêmes fichiers, ou mêmes noms (les sauvegardes rapides vont par nom). */
    boolean memeJeu(Jeu j) { return uris.equals(j.uris) || noms.equals(j.noms); }

    String nom() { return noms.get(principal); }
    String titre() { int p = nom().lastIndexOf('.'); return p > 0 ? nom().substring(0, p) : nom(); }

    JSONObject json() throws JSONException {
        JSONArray u = new JSONArray(), n = new JSONArray();
        for (Uri x : uris) u.put(x.toString());
        for (String x : noms) n.put(x);
        return new JSONObject().put("uris", u).put("noms", n).put("principal", principal);
    }

    static Jeu lire(JSONObject o) throws JSONException {
        Jeu j = new Jeu();
        JSONArray u = o.getJSONArray("uris"), n = o.getJSONArray("noms");
        for (int i = 0; i < u.length(); ++i) { j.uris.add(Uri.parse(u.getString(i))); j.noms.add(n.getString(i)); }
        j.principal = o.getInt("principal");
        return j;
    }
}
