package org.mimas.saturn;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import java.io.File;
import java.util.ArrayList;
import java.util.List;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Options graphiques, cartouche et carte MPEG. Les clés « mimas_ » sont celles du cœur (libretro_core_options.h), les
 * autres celles de l'application. Rangées dans un fichier et pas dans SharedPreferences : l'accueil et le jeu
 * sont deux processus, et chacun relit ce que l'autre a changé.
 */
final class Options {
    static final String CARTE_MPEG = "mimas_mpeg_card", VITESSE = "vitesse";

    private static final class Choix {
        final String cle, titre;
        final boolean enJeu;          // change aussi pendant le jeu
        final String[] valeurs, noms;  // la première valeur est celle de départ
        Choix(String cle, String titre, boolean enJeu, String... couples) {
            this.cle = cle; this.titre = titre; this.enJeu = enJeu;
            valeurs = new String[couples.length / 2];
            noms = new String[couples.length / 2];
            for (int i = 0; i < valeurs.length; ++i) { valeurs[i] = couples[2 * i]; noms[i] = couples[2 * i + 1]; }
        }
        int rang(JSONObject o) {
            String v = o.optString(cle, valeurs[0]);
            for (int i = 0; i < valeurs.length; ++i) if (valeurs[i].equals(v)) return i;
            return 0;
        }
    }

    private static final Choix[] CHOIX = {
        new Choix("cadre", "Taille de l'image", true, "4:3", "Écran 4:3 de la Saturn", "entier", "Lignes entières (plus net)", "etire", "Étirée sur tout l'écran"),
        new Choix("lissage", "Lissage à l'écran", true, "1", "Oui", "0", "Non, pixels nets"),
        new Choix("mimas_upscale_filter", "Agrandissement", true, "none", "Aucun", "hq4x", "hq4x", "4xbrz", "4xBRZ", "6xbrz", "6xBRZ (le plus lourd)"),
        new Choix("mimas_video_filter_type", "Filtre", true, "0", "Aucun", "1", "Bilinéaire", "2", "Bicubique", "3", "Désentrelacement adaptatif",
            "5", "Désentrelacement bob", "6", "Lignes de balayage"),
        new Choix("mimas_skipframe", "Saut d'images", true, "0", "Aucun", "1", "1 image sur 2", "2", "2 images sur 3", "3", "3 images sur 4"),
        new Choix(VITESSE, "Afficher les images par seconde", true, "0", "Non", "1", "Oui"),
        new Choix("mimas_videoformattype", "Télévision", false, "auto", "Automatique", "NTSC", "NTSC, 60 Hz", "PAL", "PAL, 50 Hz"),
        // les jeux du commerce qui veulent une cartouche RAM l'ont d'office (db.c)
        new Choix("mimas_addon_cartridge", "Cartouche", false, "512K_backup_ram", "Sauvegarde, 512 Ko", "4M_extended_ram", "RAM, 4 Mo",
            "1M_extended_ram", "RAM, 1 Mo", "none", "Aucune"),
        new Choix(CARTE_MPEG, "Carte MPEG (Video CD)", false, "disabled", "Aucune", "enabled", "Carte NTSC (celle qu'attendent les jeux)",
            "mk80310", "Carte PAL MK-80310 (la plupart des jeux sautent leurs films)"),
    };

    private static File fichier(Context c) { return Rapport.fichier(c, "options.json"); }

    static JSONObject lire(Context c) {
        try { return new JSONObject(Rapport.lire(fichier(c), 100000)); } catch (JSONException e) { return new JSONObject(); }
    }

    static String valeur(Context c, String cle) {
        JSONObject o = lire(c);
        for (Choix x : CHOIX) if (x.cle.equals(cle)) return x.valeurs[x.rang(o)];
        return "";
    }

    static void poser(Context c, String cle, String valeur) {
        JSONObject o = lire(c);
        try { o.put(cle, valeur); } catch (JSONException e) { return; }
        Rapport.ecrire(fichier(c), o.toString());
    }

    /** Donne toutes les options au code natif. */
    static void appliquer(Context c) {
        JSONObject o = lire(c);
        for (Choix x : CHOIX) Natif.option(x.cle, x.valeurs[x.rang(o)]);
    }

    /** ROM de la carte choisie : le cœur cherche ces noms dans son dossier système (libretro.c). */
    static File romMpeg(Context c) {
        return Rapport.fichier(c, valeur(c, CARTE_MPEG).equals("mk80310") ? "system/mpeg_card_mk-80310.bin" : "system/mpeg_card.bin");
    }

    /** Liste des options ; choisirRom nul pendant le jeu, où seules celles qui changent aussitôt sont montrées. */
    static void montrer(Activity a, Runnable change, Runnable choisirRom) {
        JSONObject o = lire(a);
        List<Choix> l = new ArrayList<>();
        List<String> t = new ArrayList<>();
        for (Choix x : CHOIX)
            if (x.enJeu || choisirRom != null) { l.add(x); t.add(x.titre + "\n" + x.noms[x.rang(o)]); }
        if (choisirRom != null) t.add("ROM de la carte MPEG\n" + (romMpeg(a).exists() ? "Présente, toucher pour la remplacer" : "Aucune (sert au lecteur de Video CD)"));
        new AlertDialog.Builder(a).setTitle("Options").setPositiveButton("Fermer", null)
            .setItems(t.toArray(new String[0]), (d, i) -> {
                if (i == l.size()) { choisirRom.run(); return; }
                Choix x = l.get(i);
                new AlertDialog.Builder(a).setTitle(x.titre).setSingleChoiceItems(x.noms, x.rang(o), (e, k) -> {
                    poser(a, x.cle, x.valeurs[k]);
                    e.dismiss();
                    change.run();
                    montrer(a, change, choisirRom);
                }).setOnCancelListener(e -> montrer(a, change, choisirRom)).show();
            }).show();
    }
    private Options() {}
}
