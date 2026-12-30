package org.mimas.saturn;

import android.view.Surface;

/** Entrées de libmimas_app.so (jni/application.cpp). Une seule partie par processus. */
final class Natif {
    static { System.loadLibrary("mimas_app"); }
    static final int SAUVER = 1, CHARGER = 2, REDEMARRER = 3;

    static native void demarrer(String dossier, String principal, String[] noms, int[] fds, int mode);
    /** Avant ou pendant le jeu. */
    static native void option(String cle, String valeur);
    static native void fenetre(Surface s);
    static native void tailleChangee();
    static native void boutons(int masque);
    static native void pause(boolean oui);
    static native void commande(int c);
    static native boolean arreter(int delaiMs);
    static native String erreur();
    static native String message();
    static native int images();
    static native float vitesse();
    static native float cadence();
    /** Millisecondes par image, et part de calcul du fil d'émulation (le reste : attentes, surtout du GPU). */
    static native float duree();
    static native float calcul();
    private Natif() {}
}
