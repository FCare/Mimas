package org.mimas.saturn;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/**
 * Lecture minimale d'un « tombstone » d'Android (system/core/debuggerd/proto/tombstone.proto) : signal, message
 * d'arrêt et pile du fil fautif, avec les noms de fonctions du pilote graphique.
 */
final class Tombe {
    private final ByteBuffer b;
    private long valeur;       // champ entier courant
    private byte[] octets;     // champ de longueur variable courant

    private Tombe(byte[] d) { b = ByteBuffer.wrap(d).order(ByteOrder.LITTLE_ENDIAN); }

    private long varint() {
        long v = 0;
        for (int s = 0; s < 64; s += 7) { byte x = b.get(); v |= (long) (x & 127) << s; if (x >= 0) break; }
        return v;
    }

    /** Numéro du champ suivant, 0 à la fin. */
    private int suivant() {
        if (!b.hasRemaining()) return 0;
        long cle = varint();
        valeur = 0;
        octets = null;
        switch ((int) (cle & 7)) {
            case 0: valeur = varint(); break;
            case 1: valeur = b.getLong(); break;
            case 5: valeur = b.getInt(); break;
            case 2: octets = new byte[(int) varint()]; b.get(octets); break;
            default: throw new IllegalStateException("champ inconnu");
        }
        return (int) (cle >>> 3);
    }
    private String chaine() { return new String(octets, StandardCharsets.UTF_8); }

    static String texte(byte[] d) {
        StringBuilder s = new StringBuilder(), piles = new StringBuilder();
        long fil = -1;
        Tombe t = new Tombe(d);
        for (int n; (n = t.suivant()) != 0; ) if (n == 6) fil = t.valeur;
        t = new Tombe(d);
        for (int n; (n = t.suivant()) != 0; ) {
            if (n == 10) {
                Tombe g = new Tombe(t.octets);
                for (int k; (k = g.suivant()) != 0; ) {
                    if (k == 2 || k == 4) s.append(g.chaine()).append(' ');
                    if (k == 9) s.append("adresse 0x").append(Long.toHexString(g.valeur));
                }
                s.append('\n');
            } else if (n == 14) s.append("message : ").append(t.chaine()).append('\n');
            else if (n == 16) {
                Tombe e = new Tombe(t.octets);
                long id = -1;
                byte[] corps = null;
                for (int k; (k = e.suivant()) != 0; ) { if (k == 1) id = e.valeur; if (k == 2) corps = e.octets; }
                if (id == fil && corps != null) pile(new Tombe(corps), piles);
            }
        }
        return s.append(piles).toString();
    }

    private static void pile(Tombe f, StringBuilder s) {
        int rang = 0;
        for (int n; (n = f.suivant()) != 0; ) {
            if (n == 2) s.append("fil ").append(f.chaine()).append('\n');
            if (n != 4) continue;
            Tombe c = new Tombe(f.octets);
            long pc = 0, decalage = 0;
            String fonction = "", fichier = "";
            for (int k; (k = c.suivant()) != 0; ) {
                if (k == 1) pc = c.valeur;
                if (k == 4) fonction = c.chaine();
                if (k == 5) decalage = c.valeur;
                if (k == 6) fichier = c.chaine();
            }
            s.append("  #").append(rang++).append(' ').append(fichier.substring(fichier.lastIndexOf('/') + 1)).append("+0x").append(Long.toHexString(pc));
            if (!fonction.isEmpty()) s.append(' ').append(fonction).append('+').append(decalage);
            s.append('\n');
        }
    }
}
