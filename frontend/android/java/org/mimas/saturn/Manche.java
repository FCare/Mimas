package org.mimas.saturn;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/** Manette Saturn dessinée par-dessus le jeu. Plusieurs doigts, et un doigt peut glisser d'un bouton à l'autre. */
final class Manche extends View {
    // RETRO_DEVICE_ID_JOYPAD_* ; correspondance des lettres : update_inputs, yabause/src/libretro/libretro.c
    static final int A = 1 << 0, B = 1 << 8, C = 1 << 11, X = 1 << 1, Y = 1 << 9, Z = 1 << 10, L = 1 << 12, R = 1 << 13;
    static final int START = 1 << 3, HAUT = 1 << 4, BAS = 1 << 5, GAUCHE = 1 << 6, DROITE = 1 << 7;
    private static final int MENU = 1 << 20;

    interface Ecoute { void boutons(int masque); void menu(); }

    private static final class Bouton {
        final int code; final String nom; final boolean rond; float x, y, w, h;
        Bouton(int code, String nom, boolean rond) { this.code = code; this.nom = nom; this.rond = rond; }
        void placer(float x, float y, float w, float h) { this.x = x; this.y = y; this.w = w; this.h = h; }
        /** Un peu plus grand que le dessin : entre deux boutons voisins, le doigt appuie sur les deux. */
        boolean touche(float px, float py) {
            float dx = px - x, dy = py - y;
            if (rond) return dx * dx + dy * dy < w * w * 1.6f;
            return Math.abs(dx) < w * 1.15f && Math.abs(dy) < h * 1.5f;
        }
    }

    private final Bouton[] boutons = {
        new Bouton(A, "A", true), new Bouton(B, "B", true), new Bouton(C, "C", true),
        new Bouton(X, "X", true), new Bouton(Y, "Y", true), new Bouton(Z, "Z", true),
        new Bouton(L, "L", false), new Bouton(R, "R", false), new Bouton(START, "START", false), new Bouton(MENU, "☰", false)};
    private final Paint fond = new Paint(Paint.ANTI_ALIAS_FLAG), bord = new Paint(Paint.ANTI_ALIAS_FLAG), lettre = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path croix = new Path();
    private final Ecoute ecoute;
    private float cx, cy, rayon;       // croix directionnelle
    private int doigtCroix = -1, masque = 0;

    Manche(Context c, Ecoute e) {
        super(c);
        ecoute = e;
        bord.setStyle(Paint.Style.STROKE);
        lettre.setTextAlign(Paint.Align.CENTER);
        lettre.setTypeface(Typeface.DEFAULT_BOLD);
        setContentDescription("Manette Saturn");
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        // Tout se mesure sur la hauteur ; les colonnes de part et d'autre de l'image 4:3 servent d'abord.
        float u = Math.min(h, w / 1.9f), marge = Math.max((w - h * 4f / 3) / 2, 0), col = Math.max(marge, 0.46f * u);
        float bas = h, g = col / 2, d = w - col / 2;
        rayon = 0.2f * u;
        cx = Math.max(g, rayon * 1.2f);
        cy = bas - 0.40f * u;
        float r = 0.072f * u, pas = 0.152f * u, r2 = 0.058f * u, bx = Math.min(d, w - pas - r * 1.45f);
        // Rangées en arc, comme sur la manette : la droite est plus haute que la gauche.
        for (int i = 0; i < 3; ++i) {
            boutons[i].placer(bx + (i - 1) * pas, bas - (0.33f + 0.035f * i) * u, r, r);
            boutons[3 + i].placer(bx + (i - 1) * pas * 0.93f - 0.01f * u, bas - (0.52f + 0.035f * i) * u, r2, r2);
        }
        float lh = 0.055f * u;
        boutons[6].placer(cx, h - 0.90f * u, 0.13f * u, lh);
        boutons[7].placer(w - cx, h - 0.90f * u, 0.13f * u, lh);
        boutons[8].placer(bx, bas - 0.12f * u, 0.1f * u, 0.042f * u);
        boutons[9].placer(cx, bas - 0.09f * u, 0.065f * u, 0.042f * u);
        bord.setStrokeWidth(0.004f * u);
        float e = rayon * 0.34f, q = rayon * 0.92f, c = e * 0.35f;
        croix.reset();
        croix.addRoundRect(cx - e, cy - q, cx + e, cy + q, c, c, Path.Direction.CW);
        Path k = new Path();
        k.addRoundRect(cx - q, cy - e, cx + q, cy + e, c, c, Path.Direction.CW);
        croix.op(k, Path.Op.UNION);
    }

    private void couleurs(boolean appuye) {
        fond.setColor(appuye ? 0xA0FFFFFF : 0x38FFFFFF);
        bord.setColor(0x80FFFFFF);
        lettre.setColor(appuye ? 0xFF14161C : 0xD0FFFFFF);
    }

    @Override protected void onDraw(Canvas c) {
        couleurs(false);
        c.drawPath(croix, fond);
        c.drawPath(croix, bord);
        fond.setColor(0xA0FFFFFF);
        float q = rayon * 0.68f, r = rayon * 0.2f;
        if ((masque & HAUT) != 0) c.drawCircle(cx, cy - q, r, fond);
        if ((masque & BAS) != 0) c.drawCircle(cx, cy + q, r, fond);
        if ((masque & GAUCHE) != 0) c.drawCircle(cx - q, cy, r, fond);
        if ((masque & DROITE) != 0) c.drawCircle(cx + q, cy, r, fond);
        for (Bouton b : boutons) {
            couleurs((masque & b.code) != 0);
            float a = b.rond ? b.w : b.h;
            c.drawRoundRect(b.x - b.w, b.y - b.h, b.x + b.w, b.y + b.h, a, a, fond);
            c.drawRoundRect(b.x - b.w, b.y - b.h, b.x + b.w, b.y + b.h, a, a, bord);
            lettre.setTextSize(a * (b.rond ? 1.0f : 1.05f));
            c.drawText(b.nom, b.x, b.y - (lettre.ascent() + lettre.descent()) / 2, lettre);
        }
    }

    private int directions(float x, float y) {
        float dx = x - cx, dy = y - cy;
        if (dx * dx + dy * dy < rayon * rayon * 0.05f) return 0;
        // Huit secteurs égaux.
        int s = (int) Math.round(Math.atan2(dy, dx) / (Math.PI / 4)) & 7;
        int[] m = {DROITE, DROITE | BAS, BAS, BAS | GAUCHE, GAUCHE, GAUCHE | HAUT, HAUT, HAUT | DROITE};
        return m[s];
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked(), i = e.getActionIndex();
        if (action == MotionEvent.ACTION_DOWN) requestUnbufferedDispatch(e);
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            float dx = e.getX(i) - cx, dy = e.getY(i) - cy;
            if (doigtCroix < 0 && dx * dx + dy * dy < rayon * rayon * 1.5f) doigtCroix = e.getPointerId(i);
            else if (boutons[9].touche(e.getX(i), e.getY(i))) { relacher(); ecoute.menu(); return true; }
        }
        int leve = action == MotionEvent.ACTION_POINTER_UP || action == MotionEvent.ACTION_UP ? i : -1;
        if (action == MotionEvent.ACTION_CANCEL) { relacher(); return true; }
        if (leve >= 0 && e.getPointerId(leve) == doigtCroix) doigtCroix = -1;
        int m = 0;
        for (int k = 0; k < e.getPointerCount(); ++k) {
            if (k == leve) continue;
            if (e.getPointerId(k) == doigtCroix) { m |= directions(e.getX(k), e.getY(k)); continue; }
            for (Bouton b : boutons) if (b.code != MENU && b.touche(e.getX(k), e.getY(k))) m |= b.code;
        }
        if ((m & ~masque) != 0) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        changer(m);
        return true;
    }

    private void changer(int m) {
        if (m == masque) return;
        masque = m;
        ecoute.boutons(m);
        invalidate();
    }

    void relacher() { doigtCroix = -1; changer(0); }
}
