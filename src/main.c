/*
 * Bilancio - Contabilita' e Analisi di Bilancio per Casio fx-CG50 (gint / fxsdk)
 * Navigazione completa con frecce DIREZIONALI (SU/GIU/SX/DX) + EXE / EXIT
 * Supporta espressioni aritmetiche in ogni campo (es. 133700+311900, 1200*12)
 */

#include <gint/display.h>
#include <gint/keyboard.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* =========================================================
 * COLORI E COSTANTI UI (fx-CG50: 396 x 224)
 * ========================================================= */
#define COL_BG          C_WHITE
#define COL_HEADER_BG   C_RGB(3, 9, 20)
#define COL_HEADER_FG   C_WHITE
#define COL_SUBHDR_BG   C_RGB(27, 29, 31)
#define COL_SUBHDR_FG   C_RGB(4, 10, 20)
#define COL_SEL_BG      C_RGB(4, 13, 26)
#define COL_SEL_FG      C_WHITE
#define COL_TEXT        C_BLACK
#define COL_MUTED       C_RGB(12, 13, 15)
#define COL_ACCENT      C_RGB(2, 11, 24)
#define COL_OK          C_RGB(2, 16, 6)
#define COL_ERR         C_RGB(24, 3, 3)
#define COL_BORDER      C_RGB(18, 20, 22)
#define COL_INPUT_BG    C_RGB(30, 31, 31)
#define COL_FOOTER_BG   C_RGB(28, 29, 30)
#define COL_FOOTER_FG   C_RGB(6, 7, 9)

#define SCREEN_W 396
#define SCREEN_H 224

/* =========================================================
 * PARSER ESPRESSIONI ARITMETICHE (+, -, *, /, parentesi)
 * ========================================================= */
typedef struct {
    const char *s;
    int pos;
    bool err;
} Parser;

static void skip_ws(Parser *p) {
    while (p->s[p->pos] == ' ' || p->s[p->pos] == '\t') {
        p->pos++;
    }
}

static double parse_add_sub(Parser *p);

static double parse_factor(Parser *p) {
    skip_ws(p);
    char c = p->s[p->pos];
    if (c == '+') {
        p->pos++;
        return parse_factor(p);
    }
    if (c == '-') {
        p->pos++;
        return -parse_factor(p);
    }
    if (c == '(') {
        p->pos++;
        double v = parse_add_sub(p);
        skip_ws(p);
        if (p->s[p->pos] == ')') {
            p->pos++;
        } else {
            p->err = true;
        }
        return v;
    }
    if ((c >= '0' && c <= '9') || c == '.') {
        char buf[64];
        int n = 0;
        bool has_dot = false;
        while ((p->s[p->pos] >= '0' && p->s[p->pos] <= '9') || p->s[p->pos] == '.') {
            if (p->s[p->pos] == '.') {
                if (has_dot) {
                    p->err = true;
                    return 0.0;
                }
                has_dot = true;
            }
            if (n < 62) {
                buf[n++] = p->s[p->pos];
            }
            p->pos++;
        }
        buf[n] = '\0';
        return strtod(buf, NULL);
    }
    p->err = true;
    return 0.0;
}

static double parse_mul_div(Parser *p) {
    double left = parse_factor(p);
    while (!p->err) {
        skip_ws(p);
        char op = p->s[p->pos];
        if (op == '*' || op == '/') {
            p->pos++;
            double right = parse_factor(p);
            if (op == '*') {
                left *= right;
            } else {
                if (fabs(right) < 1e-15) {
                    p->err = true;
                    return 0.0;
                }
                left /= right;
            }
        } else {
            break;
        }
    }
    return left;
}

static double parse_add_sub(Parser *p) {
    double left = parse_mul_div(p);
    while (!p->err) {
        skip_ws(p);
        char op = p->s[p->pos];
        if (op == '+' || op == '-') {
            p->pos++;
            double right = parse_mul_div(p);
            if (op == '+') left += right;
            else left -= right;
        } else {
            break;
        }
    }
    return left;
}

static bool eval_expr(const char *raw, double *out) {
    char clean[128];
    int j = 0;
    for (int i = 0; raw[i] != '\0' && j < 126; i++) {
        char c = raw[i];
        if (c == ',') c = '.';
        if (c != ' ') clean[j++] = c;
    }
    clean[j] = '\0';
    if (j == 0) return false;

    Parser p;
    p.s = clean;
    p.pos = 0;
    p.err = false;
    double val = parse_add_sub(&p);
    skip_ws(&p);
    if (p.err || p.s[p.pos] != '\0' || isnan(val) || isinf(val)) {
        return false;
    }
    *out = val;
    return true;
}

/* =========================================================
 * ARROTONDAMENTO E FORMATTAZIONE NUMERICA (PARITA' PYTHON)
 * ========================================================= */
static double r_half(double val, int dec) {
    double p = 1.0;
    for (int i = 0; i < dec; i++) p *= 10.0;
    if (val >= 0.0) {
        return floor(val * p + 0.5 + 1e-12) / p;
    }
    return -floor(-val * p + 0.5 + 1e-12) / p;
}

static long r_ceil(double val) {
    return (long)ceil(val - 1e-9);
}

static void fmt_dec(char *buf, size_t sz, double val, int dec) {
    double v = r_half(val, dec);
    if (fabs(v) < 0.5 / pow(10.0, dec)) v = 0.0;
    if (dec == 0) snprintf(buf, sz, "%ld", (long)v);
    else if (dec == 2) snprintf(buf, sz, "%.2f", v);
    else if (dec == 3) snprintf(buf, sz, "%.3f", v);
    else snprintf(buf, sz, "%.4f", v);
}

/* =========================================================
 * CONTESTO DI SCHERMO E LOG INTERMEDIO PER INPUT / RISULTATI
 * ========================================================= */
#define MAX_CTX_LINES 6
#define MAX_RES_LINES 32
#define LINE_LEN      54

static char g_title[LINE_LEN] = "ANALISI DI BILANCIO";
static char g_ctx[MAX_CTX_LINES][LINE_LEN];
static int  g_ctx_count = 0;

static char g_res[MAX_RES_LINES][LINE_LEN];
static int  g_res_types[MAX_RES_LINES]; /* 0=normal, 1=bold/accent, 2=header */
static int  g_res_count = 0;

static void set_title(const char *t) {
    snprintf(g_title, sizeof(g_title), "%s", t);
}

static void ctx_clear(void) {
    g_ctx_count = 0;
}

static void ctx_add(const char *line) {
    if (g_ctx_count < MAX_CTX_LINES) {
        snprintf(g_ctx[g_ctx_count++], LINE_LEN, "%s", line);
    } else {
        for (int i = 1; i < MAX_CTX_LINES; i++) {
            strcpy(g_ctx[i - 1], g_ctx[i]);
        }
        snprintf(g_ctx[MAX_CTX_LINES - 1], LINE_LEN, "%s", line);
    }
}

static void ctx_add_val(const char *lbl, double val, int dec) {
    char num[24], line[LINE_LEN];
    fmt_dec(num, sizeof(num), val, dec);
    snprintf(line, sizeof(line), "%s: %s", lbl, num);
    ctx_add(line);
}

static void res_clear(void) {
    g_res_count = 0;
}

static void res_line(int type, const char *txt) {
    if (g_res_count < MAX_RES_LINES) {
        g_res_types[g_res_count] = type;
        snprintf(g_res[g_res_count], LINE_LEN, "%s", txt);
        g_res_count++;
    }
}

static void res_kv(const char *k, double val, int dec) {
    char num[24], line[LINE_LEN];
    fmt_dec(num, sizeof(num), val, dec);
    snprintf(line, sizeof(line), "%-22s %s", k, num);
    res_line(0, line);
}

static void res_show_num(const char *nome, double val) {
    char b0[24], b2[24], b3[24], line[LINE_LEN];
    fmt_dec(b0, sizeof(b0), val, 0);
    fmt_dec(b2, sizeof(b2), val, 2);
    fmt_dec(b3, sizeof(b3), val, 3);
    res_line(2, nome);
    snprintf(line, sizeof(line), "  Unita' : %s", b0);
    res_line(1, line);
    snprintf(line, sizeof(line), "  Centes.: %s", b2);
    res_line(0, line);
    snprintf(line, sizeof(line), "  Milles.: %s", b3);
    res_line(0, line);
}

static void res_show_pct(const char *nome, double dec) {
    char b3[24], bp[24], line[LINE_LEN];
    fmt_dec(b3, sizeof(b3), dec, 3);
    fmt_dec(bp, sizeof(bp), dec * 100.0, 2);
    res_line(2, nome);
    snprintf(line, sizeof(line), "  Milles.: %s", b3);
    res_line(0, line);
    snprintf(line, sizeof(line), "  Perc.  : %s%%", bp);
    res_line(1, line);
}

static void res_show_days(const char *nome, double gg) {
    char b3[24], line[LINE_LEN];
    snprintf(b3, sizeof(b3), "%.3f", gg);
    res_line(2, nome);
    snprintf(line, sizeof(line), "  Esatto (gg)     : %s", b3);
    res_line(0, line);
    snprintf(line, sizeof(line), "  Eccesso (unita'): %ld", r_ceil(gg));
    res_line(1, line);
}

/* =========================================================
 * WIDGET UI GRAFICI: HEADER, FOOTER, MENU SCROLLABILE, INPUT
 * ========================================================= */
static void draw_chrome(const char *title, const char *right_info, const char *footer) {
    dclear(COL_BG);
    /* Top Header */
    drect(0, 0, SCREEN_W - 1, 21, COL_HEADER_BG);
    dtext(6, 5, COL_HEADER_FG, title);
    if (right_info && right_info[0] != '\0') {
        int len = (int)strlen(right_info);
        int x = SCREEN_W - 6 - len * 7;
        if (x < 220) x = 220;
        dtext(x, 5, C_RGB(22, 26, 31), right_info);
    }
    /* Bottom Footer */
    drect(0, SCREEN_H - 17, SCREEN_W - 1, SCREEN_H - 1, COL_FOOTER_BG);
    dline(0, SCREEN_H - 18, SCREEN_W - 1, SCREEN_H - 18, COL_BORDER);
    dtext(6, SCREEN_H - 13, COL_FOOTER_FG, footer);
}

/* Menu scrollabile con D-pad (SU/GIU/SX/DX) + scorciatoie numeriche */
static int ui_menu(const char *title, const char *const *items, int count, int *saved_idx) {
    int sel = (saved_idx && *saved_idx >= 0 && *saved_idx < count) ? *saved_idx : 0;
    int top = 0;
    const int visible = 9;
    const int row_h = 19;
    const int start_y = 25;

    while (1) {
        if (sel < top) top = sel;
        if (sel >= top + visible) top = sel - visible + 1;

        char info[20];
        snprintf(info, sizeof(info), "%d/%d", sel + 1, count);
        draw_chrome(title, info, "[SU/GIU] Scorri  [EXE] Apri  [EXIT] Indietro");

        /* Barra scorrimento laterale se count > visible */
        if (count > visible) {
            int track_y0 = start_y;
            int track_y1 = start_y + visible * row_h - 2;
            int track_h = track_y1 - track_y0;
            drect(SCREEN_W - 5, track_y0, SCREEN_W - 2, track_y1, C_RGB(26, 27, 28));
            int thumb_h = (track_h * visible) / count;
            if (thumb_h < 14) thumb_h = 14;
            int thumb_y = track_y0 + ((track_h - thumb_h) * top) / (count - visible);
            drect(SCREEN_W - 5, thumb_y, SCREEN_W - 2, thumb_y + thumb_h, COL_ACCENT);
        }

        for (int i = 0; i < visible && (top + i) < count; i++) {
            int idx = top + i;
            int y = start_y + i * row_h;
            if (idx == sel) {
                drect(4, y, SCREEN_W - 9, y + row_h - 2, COL_SEL_BG);
                drect(4, y, 7, y + row_h - 2, C_RGB(10, 24, 31));
                dtext(12, y + 3, COL_SEL_FG, items[idx]);
            } else {
                if (i % 2 == 1) {
                    drect(4, y, SCREEN_W - 9, y + row_h - 2, C_RGB(30, 30, 31));
                }
                dtext(12, y + 3, COL_TEXT, items[idx]);
            }
        }

        dupdate();

        key_event_t ev = getkey();
        int k = ev.key;
        if (k == KEY_UP) {
            sel = (sel - 1 + count) % count;
        } else if (k == KEY_DOWN) {
            sel = (sel + 1) % count;
        } else if (k == KEY_LEFT) {
            sel -= 5;
            if (sel < 0) sel = 0;
        } else if (k == KEY_RIGHT) {
            sel += 5;
            if (sel >= count) sel = count - 1;
        } else if (k == KEY_EXE) {
            if (saved_idx) *saved_idx = sel;
            return sel;
        } else if (k == KEY_EXIT) {
            if (saved_idx) *saved_idx = sel;
            return -1;
        } else if (k >= KEY_1 && k <= KEY_9) {
            int shortcut = (k - KEY_1);
            if (shortcut < count) {
                sel = shortcut;
                if (saved_idx) *saved_idx = sel;
                return sel;
            }
        }
    }
}

/* Schermata risultati scrollabile con SU/GIU */
static void ui_show_results(void) {
    int top = 0;
    const int visible = 11;
    const int row_h = 16;
    const int start_y = 24;

    while (1) {
        char info[20] = "";
        if (g_res_count > visible) {
            snprintf(info, sizeof(info), "%d-%d/%d", top + 1,
                     (top + visible < g_res_count ? top + visible : g_res_count), g_res_count);
        }
        draw_chrome(g_title, info,
                    g_res_count > visible ? "[SU/GIU] Scorri  [EXE/EXIT] Chiudi"
                                          : "[EXE / EXIT] Torna al menu");

        for (int i = 0; i < visible && (top + i) < g_res_count; i++) {
            int idx = top + i;
            int y = start_y + i * row_h;
            int t = g_res_types[idx];
            if (t == 2) {
                drect(4, y, SCREEN_W - 5, y + row_h - 1, COL_SUBHDR_BG);
                dtext(8, y + 2, COL_SUBHDR_FG, g_res[idx]);
            } else if (t == 1) {
                dtext(8, y + 2, COL_ACCENT, g_res[idx]);
            } else {
                dtext(8, y + 2, COL_TEXT, g_res[idx]);
            }
        }

        dupdate();
        key_event_t ev = getkey();
        if (ev.key == KEY_UP && top > 0) {
            top--;
        } else if (ev.key == KEY_DOWN && top + visible < g_res_count) {
            top++;
        } else if (ev.key == KEY_EXE || ev.key == KEY_EXIT) {
            return;
        }
    }
}

/* Input numerico / espressione. Ritorna false se l'utente preme EXIT. */
static bool ui_ask_raw(const char *label, const char *hint, bool optional, double default_val,
                       double *out_val, bool *was_skipped) {
    char buf[64] = "";
    int len = 0;
    const char *err_msg = NULL;

    while (1) {
        draw_chrome(g_title, optional ? "[OPZIONALE]" : "",
                    optional ? "[EXE] Salta/OK  [DEL] Canc  [EXIT] Annulla"
                             : "[EXE] Conferma  [DEL] Canc  [EXIT] Annulla");

        /* Context lines (ultimi passaggi del calcolo corrente) */
        int y = 26;
        int start_c = (g_ctx_count > 4) ? (g_ctx_count - 4) : 0;
        for (int i = start_c; i < g_ctx_count; i++) {
            dtext(8, y, COL_MUTED, g_ctx[i]);
            y += 14;
        }
        if (g_ctx_count > 0) {
            dline(6, y + 1, SCREEN_W - 7, y + 1, COL_BORDER);
            y += 6;
        }

        /* Label */
        dtext(8, y, COL_TEXT, label);
        y += 16;
        if (hint && hint[0] != '\0') {
            dtext(8, y, COL_MUTED, hint);
            y += 15;
        }

        /* Input box */
        drect(8, y, SCREEN_W - 9, y + 24, COL_INPUT_BG);
        dline(8, y, SCREEN_W - 9, y, COL_ACCENT);
        dline(8, y + 24, SCREEN_W - 9, y + 24, COL_ACCENT);
        dline(8, y, 8, y + 24, COL_ACCENT);
        dline(SCREEN_W - 9, y, SCREEN_W - 9, y + 24, COL_ACCENT);

        char disp[70];
        if (len == 0) {
            if (optional) {
                snprintf(disp, sizeof(disp), "_  (EXE = salta)");
            } else {
                char def_s[24];
                fmt_dec(def_s, sizeof(def_s), default_val,
                        fabs(default_val - round(default_val)) < 1e-9 ? 0 : 2);
                snprintf(disp, sizeof(disp), "_  (EXE = %s)", def_s);
            }
            dtext(14, y + 6, COL_MUTED, disp);
        } else {
            snprintf(disp, sizeof(disp), "%s_", buf);
            dtext(14, y + 6, COL_TEXT, disp);
        }
        y += 29;

        /* Anteprima live espressione o errore */
        if (err_msg) {
            dtext(8, y, COL_ERR, err_msg);
        } else if (len > 0) {
            double preview = 0.0;
            if (eval_expr(buf, &preview)) {
                char pbuf[48], nbuf[24];
                fmt_dec(nbuf, sizeof(nbuf), preview,
                        fabs(preview - round(preview)) < 1e-6 ? 0 : 3);
                snprintf(pbuf, sizeof(pbuf), "= %s", nbuf);
                dtext(10, y, COL_OK, pbuf);
            }
        }

        dupdate();

        key_event_t ev = getkey();
        int k = ev.key;
        err_msg = NULL;

        if (k == KEY_EXIT) {
            return false;
        } else if (k == KEY_EXE) {
            if (len == 0) {
                if (optional) {
                    if (was_skipped) *was_skipped = true;
                    return true;
                } else {
                    *out_val = default_val;
                    if (was_skipped) *was_skipped = false;
                    return true;
                }
            }
            double val = 0.0;
            if (eval_expr(buf, &val)) {
                *out_val = val;
                if (was_skipped) *was_skipped = false;
                return true;
            } else {
                err_msg = "! Espressione non valida";
            }
        } else if (k == KEY_DEL) {
            if (len > 0) buf[--len] = '\0';
        } else if (k == KEY_ACON) {
            len = 0;
            buf[0] = '\0';
        } else {
            char ch = 0;
            if (k >= KEY_0 && k <= KEY_9) ch = (char)('0' + (k - KEY_0));
            else if (k == KEY_DOT) ch = '.';
            else if (k == KEY_ADD) ch = '+';
            else if (k == KEY_SUB || k == KEY_NEG) ch = '-';
            else if (k == KEY_MUL) ch = '*';
            else if (k == KEY_DIV || k == KEY_FRAC) ch = '/';
            else if (k == KEY_LEFTP) ch = '(';
            else if (k == KEY_RIGHTP) ch = ')';

            if (ch != 0 && len < 60) {
                buf[len++] = ch;
                buf[len] = '\0';
            }
        }
    }
}

static bool ask(const char *label, double def, double *out) {
    return ui_ask_raw(label, NULL, false, def, out, NULL);
}

static bool ask_opt(const char *label, double *out, bool *has_val) {
    bool skipped = false;
    if (!ui_ask_raw(label, NULL, true, 0.0, out, &skipped)) return false;
    *has_val = !skipped;
    return true;
}

static bool ask_euro_or_qty(const char *nome, const char *q_lbl, const char *p_lbl, double *out) {
    char lbl[LINE_LEN];
    snprintf(lbl, sizeof(lbl), "%s in euro", nome);
    bool has = false;
    if (!ask_opt(lbl, out, &has)) return false;
    if (has) return true;
    double q = 0.0, p = 0.0;
    if (!ask(q_lbl, 0.0, &q)) return false;
    if (!ask(p_lbl, 0.0, &p)) return false;
    *out = q * p;
    return true;
}

/* Input data GG/MM -> codificata come mese * 100 + giorno (es. 01/04 -> 401) */
static bool ask_date_raw(const char *label, bool optional, int def_md, int *out_md, bool *has_date) {
    char buf[16] = "";
    int len = 0;
    const char *err_msg = NULL;

    while (1) {
        draw_chrome(g_title, "GG/MM", "[EXE] Conferma  [DEL] Canc  [EXIT] Annulla");
        int y = 28;
        int start_c = (g_ctx_count > 4) ? (g_ctx_count - 4) : 0;
        for (int i = start_c; i < g_ctx_count; i++) {
            dtext(8, y, COL_MUTED, g_ctx[i]);
            y += 14;
        }
        if (g_ctx_count > 0) {
            dline(6, y + 1, SCREEN_W - 7, y + 1, COL_BORDER);
            y += 6;
        }

        dtext(8, y, COL_TEXT, label);
        y += 16;
        dtext(8, y, COL_MUTED, "Formato GG/MM (usa tasto / o a b/c)");
        y += 16;

        drect(8, y, SCREEN_W - 9, y + 24, COL_INPUT_BG);
        dline(8, y, SCREEN_W - 9, y, COL_ACCENT);
        dline(8, y + 24, SCREEN_W - 9, y + 24, COL_ACCENT);
        dline(8, y, 8, y + 24, COL_ACCENT);
        dline(SCREEN_W - 9, y, SCREEN_W - 9, y + 24, COL_ACCENT);

        char disp[48];
        if (len == 0) {
            if (optional) {
                snprintf(disp, sizeof(disp), "_  (EXE = nessuna data)");
            } else if (def_md > 0) {
                snprintf(disp, sizeof(disp), "_  (EXE = %02d/%02d)", def_md % 100, def_md / 100);
            } else {
                snprintf(disp, sizeof(disp), "_  (es. 01/04)");
            }
            dtext(14, y + 6, COL_MUTED, disp);
        } else {
            snprintf(disp, sizeof(disp), "%s_", buf);
            dtext(14, y + 6, COL_TEXT, disp);
        }
        y += 30;

        if (err_msg) {
            dtext(8, y, COL_ERR, err_msg);
        }

        dupdate();
        key_event_t ev = getkey();
        int k = ev.key;
        err_msg = NULL;

        if (k == KEY_EXIT) {
            return false;
        } else if (k == KEY_EXE) {
            if (len == 0) {
                if (optional) {
                    if (has_date) *has_date = false;
                    return true;
                } else if (def_md > 0) {
                    *out_md = def_md;
                    if (has_date) *has_date = true;
                    return true;
                }
            }
            int g = 0, m = 0;
            if (sscanf(buf, "%d/%d", &g, &m) == 2 && g >= 1 && g <= 31 && m >= 1 && m <= 12) {
                *out_md = m * 100 + g;
                if (has_date) *has_date = true;
                return true;
            }
            err_msg = "! Usa formato GG/MM (es. 01/04)";
        } else if (k == KEY_DEL) {
            if (len > 0) buf[--len] = '\0';
        } else if (k == KEY_ACON) {
            len = 0;
            buf[0] = '\0';
        } else {
            char ch = 0;
            if (k >= KEY_0 && k <= KEY_9) ch = (char)('0' + (k - KEY_0));
            else if (k == KEY_DIV || k == KEY_FRAC || k == KEY_DOT) ch = '/';
            if (ch != 0 && len < 10) {
                buf[len++] = ch;
                buf[len] = '\0';
            }
        }
    }
}

/* =========================================================
 * HELPER LETTURA DIRETTA DA BILANCIO (AF, AC, RIM, PF, PC)
 * ========================================================= */
static bool read_af(double *out) {
    ctx_add("[Attivo -> per AF]");
    double imm = 0, cr_im_en = 0, cr_ac_ol = 0, cs_tot = 0, cs_ric = 0;
    if (!ask("Totale Immobilizzazioni", 0.0, &imm)) return false;
    if (!ask("Cred. ENTRO in Immob. [0]", 0.0, &cr_im_en)) return false;
    if (!ask("Cred. OLTRE in Att.Circ [0]", 0.0, &cr_ac_ol)) return false;
    if (!ask("Crediti v/soci TOTALE [0]", 0.0, &cs_tot)) return false;
    if (fabs(cs_tot) > 1e-9) {
        if (!ask("  di cui gia' richiamati [0]", 0.0, &cs_ric)) return false;
    }
    *out = (imm - cr_im_en) + cr_ac_ol + (cs_tot - cs_ric);
    ctx_add_val("AF", *out, 0);
    return true;
}

static bool read_ac(double *out) {
    ctx_add("[Attivo -> per AC]");
    double tot_ac = 0, cr_ac_ol = 0, cr_im_en = 0, cs_ric = 0, rat_a = 0;
    if (!ask("Totale Attivo circolante", 0.0, &tot_ac)) return false;
    if (!ask("Cred. OLTRE in Att.Circ [0]", 0.0, &cr_ac_ol)) return false;
    if (!ask("Cred. ENTRO in Immob. [0]", 0.0, &cr_im_en)) return false;
    if (!ask("Cred. v/soci richiamati [0]", 0.0, &cs_ric)) return false;
    if (!ask("Ratei e risconti attivi [0]", 0.0, &rat_a)) return false;
    *out = (tot_ac - cr_ac_ol) + cr_im_en + cs_ric + rat_a;
    ctx_add_val("AC", *out, 0);
    return true;
}

static bool read_rimanenze_tot(double *out) {
    bool has = false;
    if (!ask_opt("Totale Rimanenze (Attivo)", out, &has)) return false;
    if (has) return true;
    double mp = 0, sl = 0, pf = 0;
    if (!ask("  Rimanenze MP", 0.0, &mp)) return false;
    if (!ask("  Rimanenze SL", 0.0, &sl)) return false;
    if (!ask("  Rimanenze PF", 0.0, &pf)) return false;
    *out = mp + sl + pf;
    return true;
}

static bool read_pf(double *out) {
    ctx_add("[Passivo -> per PF]");
    double tfr = 0, obb_ol = 0, ban_ol = 0, alt_ol = 0;
    if (!ask("TFR [0]", 0.0, &tfr)) return false;
    if (!ask("Obbligazioni OLTRE [0]", 0.0, &obb_ol)) return false;
    if (!ask("Deb. banche/fin. OLTRE [0]", 0.0, &ban_ol)) return false;
    if (!ask("Altri debiti OLTRE [0]", 0.0, &alt_ol)) return false;
    *out = tfr + obb_ol + ban_ol + alt_ol;
    ctx_add_val("PF", *out, 0);
    return true;
}

static bool read_pc(double *out) {
    ctx_add("[Passivo -> per PC]");
    double ris = 0, tot_deb = 0, obb_ol = 0, ban_ol = 0, alt_ol = 0, rat_p = 0;
    if (!ask("Fondo rischi ed oneri [0]", 0.0, &ris)) return false;
    if (!ask("Totale Debiti", 0.0, &tot_deb)) return false;
    if (!ask("Obbligazioni OLTRE [0]", 0.0, &obb_ol)) return false;
    if (!ask("Deb. banche/fin. OLTRE [0]", 0.0, &ban_ol)) return false;
    if (!ask("Altri debiti OLTRE [0]", 0.0, &alt_ol)) return false;
    if (!ask("Ratei e risconti passivi [0]", 0.0, &rat_p)) return false;
    *out = ris + (tot_deb - obb_ol - ban_ol - alt_ol) + rat_p;
    ctx_add_val("PC", *out, 0);
    return true;
}

/* =========================================================
 * 1. CONTO ECONOMICO (ANNO i)
 * ========================================================= */
static void calc_ce_a(void) {
    set_title("1.1 A) VALORE PRODUZIONE");
    ctx_clear();
    double a1 = 0, a2 = 0, a3 = 0, a4 = 0, a5 = 0;
    bool has_a2 = false;
    if (!ask_euro_or_qty("A1 Vendite PF", "Vendite PF (unita')", "Prezzo PF (euro/u)", &a1)) return;
    ctx_add_val("A1 Vendite", a1, 0);
    if (!ask_opt("A2 Var. rim. SL+PF (+/-)", &a2, &has_a2)) return;
    if (!has_a2) {
        double psl = 0, csl = 0, ppf = 0, cdv = 0;
        if (!ask("  Produzione SL", 0.0, &psl)) return;
        if (!ask("  Consumi SL", 0.0, &csl)) return;
        if (!ask("  Produzione PF", 0.0, &ppf)) return;
        if (!ask("  Costo del venduto PF", 0.0, &cdv)) return;
        a2 = (psl - csl) + (ppf - cdv);
    }
    if (!ask("A3 Var. lavori ordinaz. [0]", 0.0, &a3)) return;
    if (!ask("A4 Incr. immob. in corso [0]", 0.0, &a4)) return;
    if (!ask("A5 Altri ricavi (fitti/plus) [0]", 0.0, &a5)) return;

    res_clear();
    res_kv("A1 Vendite PF:", a1, 2);
    res_kv("A2 Var. rim. SL+PF:", a2, 2);
    res_show_num("A) Valore della produzione", a1 + a2 + a3 + a4 + a5);
    ui_show_results();
}

static void calc_ce_b(void) {
    set_title("1.2 B) COSTI PRODUZIONE");
    ctx_clear();
    double b6 = 0, b7 = 0, b8 = 0, b9 = 0, b10 = 0, b11 = 0, b12 = 0, b13 = 0, b14 = 0;
    bool has_b9 = false, has_b11 = false;
    if (!ask_euro_or_qty("B6 Acquisti MP", "Acquisti MP (u)", "Costo MP (euro/u)", &b6)) return;
    ctx_add_val("B6 Acquisti MP", b6, 0);
    if (!ask("B7 Servizi (trasp+ut+out)", 0.0, &b7)) return;
    if (!ask("B8 Godim. beni terzi (fitti) [0]", 0.0, &b8)) return;
    if (!ask_opt("B9 Costi personale TOT", &b9, &has_b9)) return;
    if (!has_b9) {
        double sal = 0, one = 0, tfr = 0;
        if (!ask("  Salari e stipendi", 0.0, &sal)) return;
        if (!ask("  Oneri sociali", 0.0, &one)) return;
        if (!ask("  TFR", 0.0, &tfr)) return;
        b9 = sal + one + tfr;
    }
    if (!ask("B10 Ammort.+Svalut. (es. a+b)", 0.0, &b10)) return;
    if (!ask_opt("B11 -Var. rim. MP (+/-)", &b11, &has_b11)) return;
    if (!has_b11) {
        double cons = 0;
        if (!ask("  Consumi MP", 0.0, &cons)) return;
        b11 = cons - b6;
    }
    if (!ask("B12 Accantonam. rischi [0]", 0.0, &b12)) return;
    if (!ask("B13 Altri accantonamenti [0]", 0.0, &b13)) return;
    if (!ask("B14 Oneri div. (minus/insuss) [0]", 0.0, &b14)) return;

    double tot_b = b6 + b7 + b8 + b9 + b10 + b11 + b12 + b13 + b14;
    res_clear();
    res_kv("B6 Acquisti MP:", b6, 2);
    res_kv("B9 Personale:", b9, 2);
    res_kv("B11 -Var. rim. MP:", b11, 2);
    res_show_num("B) Costi della produzione", tot_b);
    ui_show_results();
}

static bool calc_asset_interest(const char *nome, int d_def, double *out_int) {
    double v = 0;
    *out_int = 0.0;
    if (!ask(nome, 0.0, &v)) return false;
    if (fabs(v) < 1e-9) return true;

    double t = 0, var = 0;
    int d_i = d_def, d_v = 0;
    bool has_dv = false;
    if (!ask("  Tasso (%)", 0.0, &t)) return false;
    if (!ask("  Riv.(+)/Sval.(-) [0]", 0.0, &var)) return false;
    if (!ask_date_raw("  Data interessi", false, d_def, &d_i, NULL)) return false;
    if (fabs(var) > 1e-9) {
        if (!ask_date_raw("  Data riv/sval", true, 0, &d_v, &has_dv)) return false;
    }
    double base = (has_dv && d_v < d_i) ? (v + var) : v;
    *out_int = base * (t / 100.0);
    ctx_add_val("  Int (+)", *out_int, 2);
    return true;
}

static bool calc_debt_interest(const char *nome, const char *oltre_lbl, const char *rimb_lbl,
                               int d_def, double *out_int) {
    double v = 0;
    *out_int = 0.0;
    if (!ask(nome, 0.0, &v)) return false;
    if (fabs(v) < 1e-9) return true;

    double ol = 0, t = 0;
    int d_i = d_def, d_r = 0;
    bool has_dr = false;
    if (!ask(oltre_lbl, 0.0, &ol)) return false;
    if (!ask("  Tasso (%)", 0.0, &t)) return false;
    if (!ask_date_raw("  Data interessi", false, d_def, &d_i, NULL)) return false;
    if (!ask_date_raw(rimb_lbl, true, 0, &d_r, &has_dr)) return false;
    double base = (has_dr && d_r < d_i) ? ol : v;
    *out_int = base * (t / 100.0);
    ctx_add_val("  Int (-)", *out_int, 2);
    return true;
}

static void calc_ce_c_auto(void) {
    set_title("1.3 C) PROV. E ONERI FIN.");
    ctx_clear();
    int d_def = 0;
    if (!ask_date_raw("Data maturazione interessi", false, 0, &d_def, NULL)) return;

    /* 1. Crediti finanziari (C16) */
    double int_cf = 0.0, v_cf = 0.0;
    if (!ask("Crediti finanziari TOT (i-1) [0]", 0.0, &v_cf)) return;
    if (fabs(v_cf) > 1e-9) {
        double cf_en = 0, t_cf = 0;
        int d_i = d_def, d_r = 0;
        bool has_dr = false;
        if (!ask("  di cui ENTRO [0]", 0.0, &cf_en)) return;
        if (!ask("  Tasso crediti fin. (%)", 0.0, &t_cf)) return;
        if (!ask_date_raw("  Data interessi", false, d_def, &d_i, NULL)) return;
        if (!ask_date_raw("  Data rimborso crediti", true, 0, &d_r, &has_dr)) return;
        double base = (has_dr && d_r < d_i) ? (v_cf - cf_en) : v_cf;
        int_cf = base * (t_cf / 100.0);
        ctx_add_val("  Int CF (+)", int_cf, 2);
    }

    double int_tstr = 0, int_tspe = 0, int_part = 0;
    if (!calc_asset_interest("Titoli strategici (Immob) [0]", d_def, &int_tstr)) return;
    if (!calc_asset_interest("Titoli speculativi (AC) [0]", d_def, &int_tspe)) return;
    if (!calc_asset_interest("Partecipazioni [0]", d_def, &int_part)) return;

    double int_ban = 0, int_obb = 0;
    if (!calc_debt_interest("Deb. banche/fin. TOT [0]", "  di cui OLTRE [0]",
                            "  Data rimborso debiti", d_def, &int_ban)) return;
    if (!calc_debt_interest("Obbligazioni TOT [0]", "  di cui OLTRE [0]",
                            "  Data rimborso obblig.", d_def, &int_obb)) return;

    double cambi = 0;
    if (!ask("Utili(+)/Perdite(-) cambi [0]", 0.0, &cambi)) return;

    double proventi = int_cf + int_tstr + int_tspe + int_part;
    double oneri = int_ban + int_obb;
    double tot_c = proventi - oneri + cambi;

    res_clear();
    res_kv("Proventi fin. (+):", proventi, 2);
    res_kv("Oneri fin. (-):", -oneri, 2);
    res_kv("Cambi (+/-):", cambi, 2);
    res_show_num("C) Proventi e oneri finanz.", tot_c);
    ui_show_results();
}

static void calc_ce_d(void) {
    set_title("1.4 D) RETTIFICHE ATT. FIN.");
    ctx_clear();
    ctx_add("(Solo titoli/partecipazioni)");
    double d18 = 0, d19 = 0;
    if (!ask("D18 Rivalutazioni fin. [0]", 0.0, &d18)) return;
    if (!ask("D19 Svalutazioni fin. [0]", 0.0, &d19)) return;
    res_clear();
    res_show_num("D) Rettifiche di valore", d18 - d19);
    ui_show_results();
}

static void calc_ce_utile(void) {
    set_title("1.5 DIFFERENZA A-B E UTILE");
    ctx_clear();
    double a = 0, b = 0, c = 0, d = 0, tf = 0, imp = 0;
    bool has_tf = false;
    if (!ask("A) Valore della produzione", 0.0, &a)) return;
    if (!ask("B) Costi della produzione", 0.0, &b)) return;
    if (!ask("C) Prov. e oneri fin. (+/-) [0]", 0.0, &c)) return;
    if (!ask("D) Rettifiche att. fin. (+/-) [0]", 0.0, &d)) return;
    double ab = a - b;
    double uai = ab + c + d;
    ctx_add_val("A - B", ab, 0);
    ctx_add_val("UAI", uai, 0);
    if (!ask_opt("Aliquota imposte (%)", &tf, &has_tf)) return;
    if (has_tf) {
        imp = uai * (tf / 100.0);
    } else {
        if (!ask("Imposte in euro [0]", 0.0, &imp)) return;
    }

    res_clear();
    res_kv("Differenza A - B:", ab, 0);
    res_kv("Utile ante imposte:", uai, 0);
    res_kv("Imposte:", imp, 2);
    res_show_num("Utile netto", uai - imp);
    ui_show_results();
}

static void menu_ce(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. A) Valore della produzione",
        "2. B) Costi della produzione",
        "3. C) Prov. e oneri fin. (DATE)",
        "4. D) Rettifiche att. finanz.",
        "5. Differenza A-B e Utile"
    };
    while (1) {
        int sc = ui_menu("1. CONTO ECONOMICO", items, 5, &idx);
        if (sc < 0) break;
        if (sc == 0) calc_ce_a();
        else if (sc == 1) calc_ce_b();
        else if (sc == 2) calc_ce_c_auto();
        else if (sc == 3) calc_ce_d();
        else if (sc == 4) calc_ce_utile();
    }
}

/* =========================================================
 * 2. CE A VALORE AGGIUNTO
 * ========================================================= */
static bool read_va(double *out) {
    double ric = 0, v_slpf = 0, inc = 0, mp = 0, serv = 0, terzi = 0, b11 = 0;
    if (!ask("Ricavi di vendita", 0.0, &ric)) return false;
    if (!ask("Var. rim. SL e PF (+/-) [0]", 0.0, &v_slpf)) return false;
    if (!ask("Incrementi immobilizz. [0]", 0.0, &inc)) return false;
    if (!ask("Costi per MP (B6)", 0.0, &mp)) return false;
    if (!ask("Costi per servizi (B7)", 0.0, &serv)) return false;
    if (!ask("Godimento beni terzi (B8) [0]", 0.0, &terzi)) return false;
    if (!ask("Voce B11 -Var. rim. MP (+/-) [0]", 0.0, &b11)) return false;
    *out = ric + v_slpf + inc - (mp + serv + terzi + b11);
    return true;
}

static void menu_ce_va(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. Valore Aggiunto (VA)",
        "2. Margine Op. Lordo (MOL)",
        "3. Margine Op. Netto (MON)"
    };
    while (1) {
        int sc = ui_menu("2. CE VALORE AGGIUNTO", items, 3, &idx);
        if (sc < 0) break;
        ctx_clear();
        if (sc == 0) {
            set_title("2.1 VALORE AGGIUNTO (VA)");
            double va = 0;
            if (!read_va(&va)) continue;
            res_clear();
            res_show_num("Valore Aggiunto (VA)", va);
            ui_show_results();
        } else if (sc == 1) {
            set_title("2.2 MARGINE OP. LORDO (MOL)");
            double va = 0, pers = 0;
            bool has_va = false;
            if (!ask_opt("VA [EXE=calcola da CE]", &va, &has_va)) continue;
            if (!has_va && !read_va(&va)) continue;
            ctx_add_val("VA", va, 0);
            if (!ask("Costi del personale (B9)", 0.0, &pers)) continue;
            res_clear();
            res_kv("Valore Aggiunto:", va, 0);
            res_show_num("MOL (EBITDA)", va - pers);
            ui_show_results();
        } else if (sc == 2) {
            set_title("2.3 MARGINE OP. NETTO (MON)");
            double mol = 0, amm = 0, acc = 0;
            bool has_mol = false;
            if (!ask_opt("MOL [EXE=calcola da CE]", &mol, &has_mol)) continue;
            if (!has_mol) {
                double va = 0, pers = 0;
                if (!read_va(&va)) continue;
                if (!ask("Costi del personale (B9)", 0.0, &pers)) continue;
                mol = va - pers;
            }
            ctx_add_val("MOL", mol, 0);
            if (!ask("Ammort. e svalutaz. (B10)", 0.0, &amm)) continue;
            if (!ask("Accantonamenti (B12+B13) [0]", 0.0, &acc)) continue;
            res_clear();
            res_kv("MOL (EBITDA):", mol, 0);
            res_show_num("MON (EBIT)", mol - amm - acc);
            ui_show_results();
        }
    }
}

/* =========================================================
 * 3. STATO PATRIMONIALE ATTIVO (ANNO i)
 * ========================================================= */
static void calc_sp_immob(void) {
    set_title("3.1 B) IMMOBILIZZAZIONI (i)");
    ctx_clear();
    double v0 = 0, amm = 0, sval = 0, riv = 0, inc = 0;
    if (!ask("Valore immobilizz. (i-1)", 0.0, &v0)) return;
    if (!ask("Ammortamenti (i) [0]", 0.0, &amm)) return;
    if (!ask("Svalutazioni (i) [0]", 0.0, &sval)) return;
    if (!ask("Rivalut./ripristini (i) [0]", 0.0, &riv)) return;
    if (!ask("Incr. immob. in corso (i) [0]", 0.0, &inc)) return;
    res_clear();
    res_show_num("Immobilizzazioni (i)", v0 - amm - sval + riv + inc);
    ui_show_results();
}

static void calc_sp_rim(void) {
    set_title("3.2 C.I) RIMANENZE FINALI");
    ctx_clear();
    double mp0 = 0, acq = 0, cmp = 0;
    if (!ask("Rim. MP (i-1)", 0.0, &mp0)) return;
    if (!ask_euro_or_qty("Acquisti MP", "Acquisti MP (u)", "Costo MP (euro/u)", &acq)) return;
    if (!ask("Consumi MP", 0.0, &cmp)) return;
    double mp1 = mp0 + acq - cmp;
    ctx_add_val("Rim. MP (i)", mp1, 2);

    double sl0 = 0, psl = 0, csl = 0;
    if (!ask("Rim. SL (i-1)", 0.0, &sl0)) return;
    if (!ask("Produzione SL", 0.0, &psl)) return;
    if (!ask("Consumi SL", 0.0, &csl)) return;
    double sl1 = sl0 + psl - csl;
    ctx_add_val("Rim. SL (i)", sl1, 2);

    double pf0 = 0, ppf = 0, cdv = 0;
    if (!ask("Rim. PF (i-1)", 0.0, &pf0)) return;
    if (!ask("Produzione PF", 0.0, &ppf)) return;
    if (!ask("Costo del venduto PF", 0.0, &cdv)) return;
    double pf1 = pf0 + ppf - cdv;

    res_clear();
    res_kv("Rim. MP (i):", mp1, 2);
    res_kv("Rim. SL (i):", sl1, 2);
    res_kv("Rim. PF (i):", pf1, 2);
    res_show_num("C.I) Totale Rimanenze (i)", mp1 + sl1 + pf1);
    ui_show_results();
}

static void calc_sp_cred_ac(void) {
    set_title("3.3 C.II) CREDITI ATT. CIRC.");
    ctx_clear();
    double c_oltre = 0, ric = 0, rot = 0, c_cli = 0;
    bool has_rot = false;
    if (!ask("Cred. v/altri OLTRE (AC i-1) [0]", 0.0, &c_oltre)) return;
    if (!ask_euro_or_qty("Vendite PF", "Vendite PF (u)", "Prezzo PF (euro/u)", &ric)) return;
    ctx_add_val("Ricavi vendite", ric, 0);
    if (!ask_opt("Rotazione crediti (volte)", &rot, &has_rot)) return;
    if (has_rot && fabs(rot) > 1e-9) {
        c_cli = ric / rot;
    } else {
        double gg = 0;
        if (!ask("Giorni giacenza crediti", 0.0, &gg)) return;
        c_cli = ric * (gg / 365.0);
    }
    res_clear();
    res_kv("Ricavi vendite:", ric, 2);
    res_kv("Crediti clienti:", c_cli, 2);
    res_show_num("C.II) Crediti att. circ. (i)", c_oltre + c_cli);
    ui_show_results();
}

static void calc_sp_disp(void) {
    set_title("3.4 C.IV) DISPONIBILITA' LIQ.");
    ctx_clear();
    double tot_p = 0, a_cs = 0, b_im = 0, c_rim = 0, c_cre = 0, c_att = 0, d_rat = 0;
    if (!ask("Totale Passivo", 0.0, &tot_p)) return;
    if (!ask("A) Crediti v/soci [0]", 0.0, &a_cs)) return;
    if (!ask("B) Immobilizzazioni", 0.0, &b_im)) return;
    if (!ask("C.I) Rimanenze", 0.0, &c_rim)) return;
    if (!ask("C.II) Crediti", 0.0, &c_cre)) return;
    if (!ask("C.III) Att. fin. non immob. [0]", 0.0, &c_att)) return;
    if (!ask("D) Ratei e risconti attivi [0]", 0.0, &d_rat)) return;
    res_clear();
    res_show_num("C.IV) Disponibilita' liquide",
                 tot_p - (a_cs + b_im + c_rim + c_cre + c_att + d_rat));
    ui_show_results();
}

static void menu_sp_att(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. B) Immobilizzazioni (Mat/Imm)",
        "2. C.I) Rimanenze finali",
        "3. C.II) Crediti att. circolante",
        "4. C.IV) Disponibilita' liquide"
    };
    while (1) {
        int sc = ui_menu("3. SP ATTIVO (ANNO i)", items, 4, &idx);
        if (sc < 0) break;
        if (sc == 0) calc_sp_immob();
        else if (sc == 1) calc_sp_rim();
        else if (sc == 2) calc_sp_cred_ac();
        else if (sc == 3) calc_sp_disp();
    }
}

/* =========================================================
 * 4. STATO PATRIMONIALE PASSIVO (ANNO i)
 * ========================================================= */
static void calc_ris_legale(void) {
    set_title("4.1 A.IV) RISERVA LEGALE");
    ctx_clear();
    double cap = 0, rl0 = 0, un0 = 0;
    if (!ask("Capitale sociale", 0.0, &cap)) return;
    if (!ask("Riserva legale (i-1)", 0.0, &rl0)) return;
    if (!ask("Utile netto (i-1)", 0.0, &un0)) return;
    double limite = 0.20 * cap;
    double rl1 = rl0 + 0.05 * un0;
    if (rl1 > limite) rl1 = limite;
    res_clear();
    res_kv("Limite 20% Cap.:", limite, 2);
    res_show_num("A.IV) Riserva legale (i)", rl1);
    ui_show_results();
}

static void calc_utile_nuovo(void) {
    set_title("4.2 A.VIII) UTILE A NUOVO");
    ctx_clear();
    double uan0 = 0, un0 = 0, cap = 0, rl0 = 0, div = 0;
    if (!ask("Utile a nuovo (i-1)", 0.0, &uan0)) return;
    if (!ask("Utile netto (i-1)", 0.0, &un0)) return;
    if (!ask("Capitale sociale", 0.0, &cap)) return;
    if (!ask("Riserva legale (i-1)", 0.0, &rl0)) return;
    if (!ask("Dividendi (i) [0]", 0.0, &div)) return;
    double rl1 = rl0 + 0.05 * un0;
    if (rl1 > 0.20 * cap) rl1 = 0.20 * cap;
    double acc_rl = rl1 - rl0;
    double uan1 = uan0 + un0 - acc_rl - div;
    res_clear();
    res_kv("Accanton. Ris. Leg.:", acc_rl, 2);
    res_show_num("A.VIII) Utile a nuovo (i)", uan1);
    ui_show_results();
}

static void calc_fondo_rischi(void) {
    set_title("4.3 B) FONDO RISCHI ED ONERI");
    ctx_clear();
    double f0 = 0, acc = 0, liq = 0;
    if (!ask("Fondo rischi (i-1)", 0.0, &f0)) return;
    if (!ask("Accantonamenti rischi (i) [0]", 0.0, &acc)) return;
    if (!ask("Liquidaz. cause legali (i) [0]", 0.0, &liq)) return;
    res_clear();
    res_show_num("B) Fondo rischi ed oneri (i)", f0 + acc - liq);
    ui_show_results();
}

static void calc_tfr(void) {
    set_title("4.4 C) TRATTAMENTO FINE RAPP.");
    ctx_clear();
    double tfr0 = 0, acc = 0, liq = 0;
    if (!ask("TFR (i-1)", 0.0, &tfr0)) return;
    if (!ask("Accantonamento TFR (i) [0]", 0.0, &acc)) return;
    if (!ask("Liquidaz. a dipendenti (i) [0]", 0.0, &liq)) return;
    res_clear();
    res_show_num("C) TFR (i)", tfr0 + acc - liq);
    ui_show_results();
}

static void calc_debiti(void) {
    set_title("4.5 D) DEBITI TOTALI (i)");
    ctx_clear();
    double obb_ol = 0, ban_ol = 0, alt_ol = 0, acq_mp = 0, serv = 0, rot = 0, d_forn = 0;
    bool has_rot = false;
    if (!ask("Obbligazioni OLTRE (i-1) [0]", 0.0, &obb_ol)) return;
    if (!ask("Deb. banche/fin. OLTRE (i-1) [0]", 0.0, &ban_ol)) return;
    if (!ask("Altri debiti OLTRE (i-1) [0]", 0.0, &alt_ol)) return;
    if (!ask_euro_or_qty("Acquisti MP", "Acquisti MP (u)", "Costo MP (euro/u)", &acq_mp)) return;
    if (!ask("Servizi (es. trasp+ut+out)", 0.0, &serv)) return;
    double tot_acq = acq_mp + serv;
    ctx_add_val("Acq. MP+Serv", tot_acq, 0);
    if (!ask_opt("Rotazione deb. forn. (volte)", &rot, &has_rot)) return;
    if (has_rot && fabs(rot) > 1e-9) {
        d_forn = tot_acq / rot;
    } else {
        double gg = 0;
        if (!ask("P. giacenza deb. forn. (gg)", 0.0, &gg)) return;
        d_forn = tot_acq * (gg / 365.0);
    }
    res_clear();
    res_kv("Acquisti MP+Serv:", tot_acq, 2);
    res_kv("Debiti fornitori:", d_forn, 2);
    res_show_num("D) Totale Debiti (i)", obb_ol + ban_ol + alt_ol + d_forn);
    ui_show_results();
}

static void menu_sp_pass(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. A.IV) Riserva legale (i)",
        "2. A.VIII) Utile a nuovo (i)",
        "3. B) Fondo rischi ed oneri",
        "4. C) TFR",
        "5. D) Debiti (e fornitori)"
    };
    while (1) {
        int sc = ui_menu("4. SP PASSIVO (ANNO i)", items, 5, &idx);
        if (sc < 0) break;
        if (sc == 0) calc_ris_legale();
        else if (sc == 1) calc_utile_nuovo();
        else if (sc == 2) calc_fondo_rischi();
        else if (sc == 3) calc_tfr();
        else if (sc == 4) calc_debiti();
    }
}

/* =========================================================
 * 5. RICLASSIFICAZIONE SP (DIRETTAMENTE DAL FOGLIO)
 * ========================================================= */
static void menu_ricl(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. Attivita' fisse (AF)",
        "2. Attivita' correnti (AC)",
        "3. Liquidita' diff. (LD) e LI",
        "4. Passivita' consolidate (PF)",
        "5. Passivita' correnti (PC)",
        "6. Cap. Permanente (CP) e CT"
    };
    while (1) {
        int sc = ui_menu("5. RICLASSIFICAZIONE SP", items, 6, &idx);
        if (sc < 0) break;
        ctx_clear();
        if (sc == 0) {
            set_title("5.1 ATTIVITA' FISSE (AF)");
            double af = 0;
            if (!read_af(&af)) continue;
            res_clear();
            res_show_num("Attivita' fisse (AF)", af);
            ui_show_results();
        } else if (sc == 1) {
            set_title("5.2 ATTIVITA' CORRENTI (AC)");
            double ac = 0;
            if (!read_ac(&ac)) continue;
            res_clear();
            res_show_num("Attivita' correnti (AC)", ac);
            ui_show_results();
        } else if (sc == 2) {
            set_title("5.3 LIQUIDITA' DIFF. E LI");
            double ac = 0, rim = 0, li = 0;
            if (!read_ac(&ac)) continue;
            if (!read_rimanenze_tot(&rim)) continue;
            if (!ask("Cassa/banca (Disp. liquide)", 0.0, &li)) continue;
            double ld = ac - rim - li;
            res_clear();
            res_kv("AC:", ac, 0);
            res_kv("LD + LI:", ld + li, 0);
            res_show_num("Liquidita' differite (LD)", ld);
            ui_show_results();
        } else if (sc == 3) {
            set_title("5.4 PASSIVITA' CONSOL. (PF)");
            double pf = 0;
            if (!read_pf(&pf)) continue;
            res_clear();
            res_show_num("Passivita' consolidate (PF)", pf);
            ui_show_results();
        } else if (sc == 4) {
            set_title("5.5 PASSIVITA' CORRENTI (PC)");
            double pc = 0;
            if (!read_pc(&pc)) continue;
            res_clear();
            res_show_num("Passivita' correnti (PC)", pc);
            ui_show_results();
        } else if (sc == 5) {
            set_title("5.6 CAP. PERMANENTE E CT");
            double cn = 0, pf = 0, tot_p = 0, pc = 0, ct = 0;
            bool has_totp = false;
            if (!ask("Patrimonio netto (CN)", 0.0, &cn)) continue;
            if (!read_pf(&pf)) continue;
            if (!ask_opt("Totale Passivo [EXE=calcola PC]", &tot_p, &has_totp)) continue;
            if (has_totp) {
                ct = tot_p - cn;
                pc = ct - pf;
            } else {
                if (!read_pc(&pc)) continue;
                ct = pf + pc;
            }
            res_clear();
            res_kv("PF (Pass. cons.):", pf, 0);
            res_kv("PC (Pass. corr.):", pc, 0);
            res_kv("CT (Cap. di terzi):", ct, 0);
            res_show_num("Capitale permanente (CP)", cn + pf);
            ui_show_results();
        }
    }
}

/* =========================================================
 * 6. MARGINI E LIQUIDITA' (DIRETTAMENTE DAL FOGLIO)
 * ========================================================= */
static void menu_margini(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. Margine struttura (CN - AF)",
        "2. Margine tesoreria (LD+LI-PC)",
        "3. Cap. circolante netto (AC-PC)",
        "4. Quick ratio ((LD+LI)/PC)",
        "5. Current ratio (AC/PC)"
    };
    while (1) {
        int sc = ui_menu("6. MARGINI E LIQUIDITA'", items, 5, &idx);
        if (sc < 0) break;
        ctx_clear();
        if (sc == 0) {
            set_title("6.1 MARGINE DI STRUTTURA");
            double cn = 0, af = 0;
            if (!ask("Patrimonio netto (CN)", 0.0, &cn)) continue;
            if (!read_af(&af)) continue;
            res_clear();
            res_kv("CN:", cn, 0);
            res_kv("AF:", af, 0);
            res_show_num("Margine di struttura (MS)", cn - af);
            ui_show_results();
        } else if (sc == 1) {
            set_title("6.2 MARGINE DI TESORERIA");
            double ac = 0, rim = 0, pc = 0;
            if (!read_ac(&ac)) continue;
            if (!read_rimanenze_tot(&rim)) continue;
            if (!read_pc(&pc)) continue;
            res_clear();
            res_kv("LD + LI:", ac - rim, 0);
            res_kv("PC:", pc, 0);
            res_show_num("Margine di tesoreria (MT)", (ac - rim) - pc);
            ui_show_results();
        } else if (sc == 2) {
            set_title("6.3 CAP. CIRCOLANTE NETTO");
            double ac = 0, pc = 0;
            if (!read_ac(&ac)) continue;
            if (!read_pc(&pc)) continue;
            res_clear();
            res_kv("AC:", ac, 0);
            res_kv("PC:", pc, 0);
            res_show_num("Capitale circ. netto (CCN)", ac - pc);
            ui_show_results();
        } else if (sc == 3) {
            set_title("6.4 QUICK RATIO");
            double ac = 0, rim = 0, pc = 0;
            if (!read_ac(&ac)) continue;
            if (!read_rimanenze_tot(&rim)) continue;
            if (!read_pc(&pc)) continue;
            res_clear();
            res_kv("LD + LI:", ac - rim, 0);
            res_kv("PC:", pc, 0);
            if (fabs(pc) > 1e-9) res_show_num("Quick ratio", (ac - rim) / pc);
            else res_line(2, "! Divisione per zero (PC=0)");
            ui_show_results();
        } else if (sc == 4) {
            set_title("6.5 CURRENT RATIO");
            double ac = 0, pc = 0;
            if (!read_ac(&ac)) continue;
            if (!read_pc(&pc)) continue;
            res_clear();
            res_kv("AC:", ac, 0);
            res_kv("PC:", pc, 0);
            if (fabs(pc) > 1e-9) res_show_num("Current ratio", ac / pc);
            else res_line(2, "! Divisione per zero (PC=0)");
            ui_show_results();
        }
    }
}

/* =========================================================
 * 7. COMPOSIZIONE E STRUTTURA (DIRETTAMENTE DAL FOGLIO)
 * ========================================================= */
static void menu_struttura(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. Rigidita' impieghi (AF/CI)",
        "2. Elasticita' impieghi (AC/CI)",
        "3. Rigidita' fonti (CP/CA)",
        "4. Elasticita' fonti (PC/CA)",
        "5. Indipendenza fin. (CN/CA)",
        "6. Indebitamento (CT/CA)",
        "7. Rapporto indebit. (i = CT/CN)"
    };
    while (1) {
        int sc = ui_menu("7. INDICI DI STRUTTURA", items, 7, &idx);
        if (sc < 0) break;
        ctx_clear();
        if (sc == 0) {
            set_title("7.1 RIGIDITA' IMPIEGHI");
            double af = 0, ci = 0;
            if (!read_af(&af)) continue;
            if (!ask("Totale Attivo", 0.0, &ci)) continue;
            res_clear();
            res_kv("AF:", af, 0);
            if (fabs(ci) > 1e-9) res_show_pct("Rigidita' impieghi", af / ci);
            ui_show_results();
        } else if (sc == 1) {
            set_title("7.2 ELASTICITA' IMPIEGHI");
            double ac = 0, ci = 0;
            if (!read_ac(&ac)) continue;
            if (!ask("Totale Attivo", 0.0, &ci)) continue;
            res_clear();
            res_kv("AC:", ac, 0);
            if (fabs(ci) > 1e-9) res_show_pct("Elasticita' impieghi", ac / ci);
            ui_show_results();
        } else if (sc == 2) {
            set_title("7.3 RIGIDITA' FONTI");
            double cn = 0, pf = 0, ca = 0;
            if (!ask("Patrimonio netto (CN)", 0.0, &cn)) continue;
            if (!read_pf(&pf)) continue;
            if (!ask("Totale Passivo", 0.0, &ca)) continue;
            res_clear();
            res_kv("CP (CN+PF):", cn + pf, 0);
            if (fabs(ca) > 1e-9) res_show_pct("Rigidita' fonti", (cn + pf) / ca);
            ui_show_results();
        } else if (sc == 3) {
            set_title("7.4 ELASTICITA' FONTI");
            double pc = 0, ca = 0;
            if (!read_pc(&pc)) continue;
            if (!ask("Totale Passivo", 0.0, &ca)) continue;
            res_clear();
            res_kv("PC:", pc, 0);
            if (fabs(ca) > 1e-9) res_show_pct("Elasticita' fonti", pc / ca);
            ui_show_results();
        } else if (sc == 4) {
            set_title("7.5 INDIPENDENZA FIN.");
            double i_val = 0;
            bool has_i = false;
            if (!ask_opt("Rapp. indebit. i [EXE=bilancio]", &i_val, &has_i)) continue;
            res_clear();
            if (has_i) {
                res_show_pct("Indipendenza fin. 1/(1+i)", 1.0 / (1.0 + i_val));
            } else {
                double cn = 0, ca = 0;
                if (!ask("Patrimonio netto (CN)", 0.0, &cn)) continue;
                if (!ask("Totale Passivo", 0.0, &ca)) continue;
                if (fabs(ca) > 1e-9) res_show_pct("Indipendenza fin.", cn / ca);
            }
            ui_show_results();
        } else if (sc == 5) {
            set_title("7.6 INDEBITAMENTO (CT/CA)");
            double i_val = 0;
            bool has_i = false;
            if (!ask_opt("Rapp. indebit. i [EXE=bilancio]", &i_val, &has_i)) continue;
            res_clear();
            if (has_i) {
                res_show_pct("Indebitamento i/(1+i)", i_val / (1.0 + i_val));
            } else {
                double cn = 0, ca = 0;
                if (!ask("Patrimonio netto (CN)", 0.0, &cn)) continue;
                if (!ask("Totale Passivo", 0.0, &ca)) continue;
                if (fabs(ca) > 1e-9) res_show_pct("Indebitamento (CT/CA)", (ca - cn) / ca);
            }
            ui_show_results();
        } else if (sc == 6) {
            set_title("7.7 RAPPORTO INDEBIT. (i)");
            double ind = 0;
            bool has_ind = false;
            if (!ask_opt("Indipendenza (%) [EXE=bilancio]", &ind, &has_ind)) continue;
            res_clear();
            if (has_ind && fabs(ind) > 1e-9) {
                double p = ind / 100.0;
                res_show_num("Rapporto indebitamento i", (1.0 - p) / p);
            } else {
                double cn = 0, ca = 0;
                if (!ask("Patrimonio netto (CN)", 0.0, &cn)) continue;
                if (!ask("Totale Passivo", 0.0, &ca)) continue;
                if (fabs(cn) > 1e-9) res_show_num("Rapporto indebitamento i", (ca - cn) / cn);
            }
            ui_show_results();
        }
    }
}

/* =========================================================
 * 8. PERIODI, ROTAZIONI E CICLI (DIRETTAMENTE DAL FOGLIO)
 * ========================================================= */
static bool calc_mp_idx(double *gg, double *rot, double *out_acq) {
    double r0 = 0, r1 = 0, acq = 0;
    if (!ask("Rim. MP iniziali (t-1)", 0.0, &r0)) return false;
    if (!ask("Rim. MP finali (t)", 0.0, &r1)) return false;
    if (!ask("Costi per MP / Materie (B6)", 0.0, &acq)) return false;
    double gm = (r0 + r1) / 2.0;
    double cons = r0 + acq - r1;
    *gg = (fabs(cons) > 1e-9) ? ((gm / cons) * 365.0) : 0.0;
    *rot = (fabs(gm) > 1e-9) ? (cons / gm) : 0.0;
    if (out_acq) *out_acq = acq;
    return true;
}

static bool calc_deb_idx(bool has_acq, double acq_mp_in, double *gg, double *rot) {
    double deb = 0, acq_mp = acq_mp_in, serv = 0;
    if (!ask("Debiti v/fornitori", 0.0, &deb)) return false;
    if (!has_acq && !ask("Costi per MP / Materie (B6)", 0.0, &acq_mp)) return false;
    if (!ask("Costi per servizi (B7)", 0.0, &serv)) return false;
    double tot = acq_mp + serv;
    *gg = (fabs(tot) > 1e-9) ? ((deb / tot) * 365.0) : 0.0;
    *rot = (fabs(deb) > 1e-9) ? (tot / deb) : 0.0;
    return true;
}

static bool calc_sl_idx(bool has_cp, double cp_in, double *gg, double *rot, double *out_cp) {
    double r0 = 0, r1 = 0, cp = cp_in;
    if (!ask("Rim. SL iniziali (t-1)", 0.0, &r0)) return false;
    if (!ask("Rim. SL finali (t)", 0.0, &r1)) return false;
    if (!has_cp && !ask("Costi della produzione (B)", 0.0, &cp)) return false;
    double gm = (r0 + r1) / 2.0;
    *gg = (fabs(cp) > 1e-9) ? ((gm / cp) * 365.0) : 0.0;
    *rot = (fabs(gm) > 1e-9) ? (cp / gm) : 0.0;
    if (out_cp) *out_cp = cp;
    return true;
}

static bool calc_pf_idx(bool has_cp, double cp_in, double *gg, double *rot) {
    double r0 = 0, r1 = 0, cp = cp_in;
    if (!ask("Rim. PF iniziali (t-1)", 0.0, &r0)) return false;
    if (!ask("Rim. PF finali (t)", 0.0, &r1)) return false;
    if (!has_cp && !ask("Costi della produzione (B)", 0.0, &cp)) return false;
    double gm = (r0 + r1) / 2.0;
    *gg = (fabs(cp) > 1e-9) ? ((gm / cp) * 365.0) : 0.0;
    *rot = (fabs(gm) > 1e-9) ? (cp / gm) : 0.0;
    return true;
}

static bool calc_cred_idx(double *gg, double *rot) {
    double cr = 0, ric = 0;
    if (!ask("Crediti v/clienti", 0.0, &cr)) return false;
    if (!ask("Ricavi di vendita", 0.0, &ric)) return false;
    *gg = (fabs(ric) > 1e-9) ? ((cr / ric) * 365.0) : 0.0;
    *rot = (fabs(cr) > 1e-9) ? (ric / cr) : 0.0;
    return true;
}

static void menu_cicli(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. Giacenza e Rotazione MP",
        "2. Giacenza e Rotazione Debiti",
        "3. Periodo prod. e Rotazione SL",
        "4. Giacenza e Rotazione PF",
        "5. Giacenza e Rotazione Crediti",
        "6. Ciclo Tecnico, Econ. e Monet."
    };
    while (1) {
        int sc = ui_menu("8. ROTAZIONI E CICLI", items, 6, &idx);
        if (sc < 0) break;
        ctx_clear();
        double gg = 0, rot = 0;
        if (sc == 0) {
            set_title("8.1 GIACENZA E ROTAZIONE MP");
            if (!calc_mp_idx(&gg, &rot, NULL)) continue;
            res_clear();
            res_show_days("Periodo giacenza MP", gg);
            res_show_num("Rotazione MP", rot);
            ui_show_results();
        } else if (sc == 1) {
            set_title("8.2 GIACENZA E ROT. DEBITI");
            if (!calc_deb_idx(false, 0.0, &gg, &rot)) continue;
            res_clear();
            res_show_days("Periodo giacenza debiti", gg);
            res_show_num("Rotazione debiti forn.", rot);
            ui_show_results();
        } else if (sc == 2) {
            set_title("8.3 PERIODO PROD. E ROT. SL");
            if (!calc_sl_idx(false, 0.0, &gg, &rot, NULL)) continue;
            res_clear();
            res_show_days("Periodo di produzione (SL)", gg);
            res_show_num("Rotazione SL", rot);
            ui_show_results();
        } else if (sc == 3) {
            set_title("8.4 GIACENZA E ROTAZIONE PF");
            if (!calc_pf_idx(false, 0.0, &gg, &rot)) continue;
            res_clear();
            res_show_days("Periodo giacenza PF", gg);
            res_show_num("Rotazione PF", rot);
            ui_show_results();
        } else if (sc == 4) {
            set_title("8.5 GIACENZA E ROT. CREDITI");
            if (!calc_cred_idx(&gg, &rot)) continue;
            res_clear();
            res_show_days("Periodo giacenza crediti", gg);
            res_show_num("Rotazione crediti clienti", rot);
            ui_show_results();
        } else if (sc == 5) {
            set_title("8.6 CICLO TECN., ECON., MONET.");
            double pmp = 0, pdeb = 0, pprod = 0, ppf = 0, pcred = 0, acq_mp = 0, cp = 0, tmp = 0;
            if (!calc_mp_idx(&pmp, &tmp, &acq_mp)) continue;
            ctx_add_val("P_MP (gg)", pmp, 2);
            if (!calc_deb_idx(true, acq_mp, &pdeb, &tmp)) continue;
            ctx_add_val("P_deb (gg)", pdeb, 2);
            if (!calc_sl_idx(false, 0.0, &pprod, &tmp, &cp)) continue;
            ctx_add_val("P_SL (gg)", pprod, 2);
            if (!calc_pf_idx(true, cp, &ppf, &tmp)) continue;
            ctx_add_val("P_PF (gg)", ppf, 2);
            if (!calc_cred_idx(&pcred, &tmp)) continue;

            res_clear();
            char line[LINE_LEN];
            snprintf(line, sizeof(line), "MP:%.2f Deb:%.2f SL:%.2f PF:%.2f Cr:%.2f",
                     pmp, pdeb, pprod, ppf, pcred);
            res_line(0, line);
            res_show_days("Ciclo tecnico", pprod);
            res_show_days("Ciclo economico", pmp + pprod + ppf);
            res_show_days("Ciclo monetario", pmp - pdeb + pprod + ppf + pcred);
            ui_show_results();
        }
    }
}

/* =========================================================
 * 9. REDDITIVITA' (ROS, ROI, ROA, ROE, ROD, WACC)
 * ========================================================= */
static void calc_ros(void) {
    set_title("9.1 ROS");
    ctx_clear();
    double mon = 0, ric = 0;
    if (!ask("Differenza A - B (MON)", 0.0, &mon)) return;
    if (!ask("Ricavi di vendita", 0.0, &ric)) return;
    res_clear();
    if (fabs(ric) > 1e-9) res_show_pct("ROS", mon / ric);
    ui_show_results();
}

static void calc_roi(void) {
    static int m_idx = 0;
    static const char *const methods[] = {
        "1. Da ROS (%) e Rotazione",
        "2. Da Bilancio (A-B / CI op.)"
    };
    int m = ui_menu("9.2 ROI - SCEGLI METODO", methods, 2, &m_idx);
    if (m < 0) return;
    set_title("9.2 ROI");
    ctx_clear();
    res_clear();
    if (m == 0) {
        double ros = 0, rot = 0;
        if (!ask("ROS (%)", 0.0, &ros)) return;
        if (!ask("Rotazione capitale", 0.0, &rot)) return;
        res_show_pct("ROI", (ros / 100.0) * rot);
    } else {
        double mon = 0, tot_a = 0, imm_f = 0, att_f = 0, disp = 0;
        if (!ask("Differenza A - B (MON)", 0.0, &mon)) return;
        if (!ask("Totale Attivo", 0.0, &tot_a)) return;
        if (!ask("Immob. finanziarie (es. a+b) [0]", 0.0, &imm_f)) return;
        if (!ask("Att. fin. non immob./Tit. AC [0]", 0.0, &att_f)) return;
        if (!ask("Cassa/banca (Disp. liquide) [0]", 0.0, &disp)) return;
        double ci_op = tot_a - imm_f - att_f - disp;
        res_kv("CI operativo:", ci_op, 0);
        if (fabs(ci_op) > 1e-9) res_show_pct("ROI", mon / ci_op);
    }
    ui_show_results();
}

static void calc_roa(void) {
    set_title("9.3 ROA");
    ctx_clear();
    double ab = 0, c15 = 0, c16 = 0, atip = 0, ci = 0;
    if (!ask("Differenza A - B", 0.0, &ab)) return;
    if (!ask("Prov. da partecipaz. (C15) [0]", 0.0, &c15)) return;
    if (!ask("Altri prov. finanziari (C16) [0]", 0.0, &c16)) return;
    if (!ask("Risultato atipico [0]", 0.0, &atip)) return;
    if (!ask("Totale Attivo", 0.0, &ci)) return;
    res_clear();
    if (fabs(ci) > 1e-9) res_show_pct("ROA", (ab + c15 + c16 + atip) / ci);
    ui_show_results();
}

static void calc_roe_bil(void) {
    set_title("9.4 ROE (DA BILANCIO)");
    ctx_clear();
    double un = 0, cn = 0;
    if (!ask("Utile netto", 0.0, &un)) return;
    if (!ask("Patrimonio netto", 0.0, &cn)) return;
    res_clear();
    if (fabs(cn) > 1e-9) res_show_pct("ROE", un / cn);
    ui_show_results();
}

static void calc_roe_leva(void) {
    set_title("9.5 ROE (LEVA FINANZIARIA)");
    ctx_clear();
    double roi = 0, roi_in = 0, rod = 0, i_val = 0, i_in = 0;
    bool has_roi = false, has_i = false;

    if (!ask_opt("ROI (%)", &roi_in, &has_roi)) return;
    if (has_roi) {
        roi = roi_in / 100.0;
    } else {
        double ros = 0, rot = 0;
        if (!ask("ROS (%)", 0.0, &ros)) return;
        if (!ask("Rotazione capitale", 0.0, &rot)) return;
        roi = (ros / 100.0) * rot;
    }
    ctx_add_val("ROI", roi, 3);

    if (!ask("ROD / Onerosita' debito (%)", 0.0, &rod)) return;
    rod /= 100.0;

    if (!ask_opt("Rapporto indebitamento i", &i_in, &has_i)) return;
    if (has_i) {
        i_val = i_in;
    } else {
        double ind = 0;
        bool has_ind = false;
        if (!ask_opt("Indipendenza fin. (%)", &ind, &has_ind)) return;
        if (has_ind && fabs(ind) > 1e-9) {
            double p = ind / 100.0;
            i_val = (1.0 - p) / p;
        } else {
            double cn = 0, ca = 0;
            if (!ask("Patrimonio netto (CN)", 0.0, &cn)) return;
            if (!ask("Totale Passivo", 0.0, &ca)) return;
            i_val = (fabs(cn) > 1e-9) ? ((ca - cn) / cn) : 0.0;
        }
    }
    ctx_add_val("Rapp. i", i_val, 3);

    double tf_in = 0, one_minus_tf = 1.0;
    bool has_tf = false;
    if (!ask_opt("Aliquota fiscale Tf (%)", &tf_in, &has_tf)) return;
    if (has_tf) {
        one_minus_tf = 1.0 - (tf_in / 100.0);
    } else {
        double un = 0;
        bool has_un = false;
        if (!ask_opt("Utile netto [EXE=lordo]", &un, &has_un)) return;
        if (has_un) {
            double uai = 0;
            if (!ask("Utile ante imposte", 0.0, &uai)) return;
            one_minus_tf = (fabs(uai) > 1e-9) ? (un / uai) : 1.0;
        }
    }

    double roe_lordo = roi + (roi - rod) * i_val;
    double roe_netto = roe_lordo * one_minus_tf;

    res_clear();
    res_kv("ROI:", roi, 3);
    res_kv("Rapporto i:", i_val, 3);
    res_kv("ROE lordo:", roe_lordo, 3);
    res_show_pct("ROE netto", roe_netto);
    ui_show_results();
}

static void calc_rod(void) {
    set_title("9.6 ROD (RETURN ON DEBTS)");
    ctx_clear();
    double of = 0, tot_d = 0, forn = 0;
    if (!ask("Oneri finanziari", 0.0, &of)) return;
    if (!ask("Totale Debiti", 0.0, &tot_d)) return;
    if (!ask("Debiti v/fornitori [0]", 0.0, &forn)) return;
    double deb_fin = tot_d - forn;
    res_clear();
    res_kv("Debiti finanziari:", deb_fin, 0);
    if (fabs(deb_fin) > 1e-9) res_show_pct("ROD", of / deb_fin);
    ui_show_results();
}

static void calc_wacc(void) {
    set_title("9.7 WACC");
    ctx_clear();
    double un = 0, of = 0, ci = 0;
    if (!ask("Utile netto", 0.0, &un)) return;
    if (!ask("Oneri finanziari", 0.0, &of)) return;
    if (!ask("Totale Attivo", 0.0, &ci)) return;
    res_clear();
    if (fabs(ci) > 1e-9) res_show_pct("WACC", (un + of) / ci);
    ui_show_results();
}

static void menu_redditivita(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. ROS",
        "2. ROI",
        "3. ROA",
        "4. ROE (da Bilancio)",
        "5. ROE (da Leva Finanziaria)",
        "6. ROD",
        "7. WACC"
    };
    while (1) {
        int sc = ui_menu("9. REDDITIVITA'", items, 7, &idx);
        if (sc < 0) break;
        if (sc == 0) calc_ros();
        else if (sc == 1) calc_roi();
        else if (sc == 2) calc_roa();
        else if (sc == 3) calc_roe_bil();
        else if (sc == 4) calc_roe_leva();
        else if (sc == 5) calc_rod();
        else if (sc == 6) calc_wacc();
    }
}

/* =========================================================
 * 10. LEVA FINANZIARIA (i max, i ottimo, Confronto)
 * ========================================================= */
static bool read_roi_leva(double *out_roi) {
    double roi_in = 0;
    bool has_roi = false;
    if (!ask_opt("ROI (%)", &roi_in, &has_roi)) return false;
    if (has_roi) {
        *out_roi = roi_in / 100.0;
        return true;
    }
    double ros = 0, rot = 0;
    if (!ask("ROS (%)", 0.0, &ros)) return false;
    if (!ask("Rotazione capitale", 0.0, &rot)) return false;
    *out_roi = (ros / 100.0) * rot;
    return true;
}

static void calc_imax(void) {
    static int t_idx = 0;
    static const char *const types[] = {
        "1. ROD fisso (%)",
        "2. ROD variabile: ROD / i = C"
    };
    int m = ui_menu("10.2 i MAX - TIPO ROD", types, 2, &t_idx);
    if (m < 0) return;

    set_title("10.2 INDEBITAMENTO MAX (ROE=0)");
    ctx_clear();
    double roi = 0;
    if (!read_roi_leva(&roi)) return;
    ctx_add_val("ROI", roi, 3);

    res_clear();
    res_kv("ROI:", roi, 3);
    if (m == 1) {
        double c = 0;
        if (!ask("ROD / indebitamento (C)", 0.0, &c)) return;
        if (c > 0.0) {
            double delta = roi * roi + 4.0 * c * roi;
            double imax = (roi + sqrt(delta)) / (2.0 * c);
            res_show_num("i max (ROE = 0)", imax);
        }
    } else {
        double rod = 0;
        if (!ask("Onerosita' debito ROD (%)", 0.0, &rod)) return;
        rod /= 100.0;
        if (rod > roi) {
            res_show_num("i max (ROE = 0)", roi / (rod - roi));
        } else {
            res_line(2, "ROI >= ROD: sempre positivo!");
        }
    }
    ui_show_results();
}

static void calc_iopt(void) {
    set_title("10.3 INDEBITAMENTO OTTIMO");
    ctx_clear();
    double roi = 0, c = 0;
    if (!read_roi_leva(&roi)) return;
    ctx_add_val("ROI", roi, 3);
    if (!ask("ROD / indebitamento (C)", 0.0, &c)) return;
    res_clear();
    res_kv("ROI:", roi, 3);
    if (fabs(c) > 1e-9) {
        double istar = roi / (2.0 * c);
        double rod_star = c * istar;
        double roe_max = roi + (roi - rod_star) * istar;
        res_show_num("i* ottimo (ROE max)", istar);
        res_show_pct("ROE lordo max", roe_max);
    }
    ui_show_results();
}

static void calc_confronto_fin(void) {
    set_title("10.4 CONFRONTO 2 FINANZIAMENTI");
    ctx_clear();
    double mon = 0, ci = 0;
    if (!ask("Differenza A - B (MON)", 0.0, &mon)) return;
    if (!ask("Totale Attivo (CI)", 0.0, &ci)) return;
    double roi = (fabs(ci) > 1e-9) ? (mon / ci) : 0.0;
    ctx_add_val("ROI", roi, 3);

    double roe_arr[2] = {0.0, 0.0};
    for (int k = 0; k < 2; k++) {
        ctx_add(k == 0 ? "[Finanziamento 1]" : "[Finanziamento 2]");
        double ind = 0, i_v = 0, ct = 0, rod = 0, rod_in = 0;
        bool has_ind = false, has_rod = false;
        if (!ask_opt("Indipendenza fin. (%)", &ind, &has_ind)) return;
        if (has_ind && fabs(ind) > 1e-9) {
            double p = ind / 100.0;
            i_v = (1.0 - p) / p;
            ct = ci * (1.0 - p);
        } else {
            if (!ask("Debito CT", 0.0, &ct)) return;
            i_v = (fabs(ci - ct) > 1e-9) ? (ct / (ci - ct)) : 0.0;
        }
        if (!ask_opt("Onerosita' ROD (%)", &rod_in, &has_rod)) return;
        if (has_rod) {
            rod = rod_in / 100.0;
        } else {
            double of = 0;
            if (!ask("Oneri finanziari OF", 0.0, &of)) return;
            rod = (fabs(ct) > 1e-9) ? (of / ct) : 0.0;
        }
        roe_arr[k] = roi + (roi - rod) * i_v;
        ctx_add_val(k == 0 ? "ROE 1" : "ROE 2", roe_arr[k], 3);
    }

    res_clear();
    res_kv("ROI:", roi, 3);
    res_kv("ROE 1:", roe_arr[0], 3);
    res_kv("ROE 2:", roe_arr[1], 3);
    if (roe_arr[0] >= roe_arr[1]) {
        res_show_pct("Conviene FINANZ. 1", roe_arr[0]);
    } else {
        res_show_pct("Conviene FINANZ. 2", roe_arr[1]);
    }
    ui_show_results();
}

static void menu_leva_fin(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. ROE (da Leva Finanziaria)",
        "2. Indebitamento max (ROE=0)",
        "3. Indebitamento ottimo (max)",
        "4. Confronto 2 finanziamenti"
    };
    while (1) {
        int sc = ui_menu("10. LEVA FINANZIARIA", items, 4, &idx);
        if (sc < 0) break;
        if (sc == 0) calc_roe_leva();
        else if (sc == 1) calc_imax();
        else if (sc == 2) calc_iopt();
        else if (sc == 3) calc_confronto_fin();
    }
}

/* =========================================================
 * 11. PUNTO DI PAREGGIO (BEP) E LEVA OPERATIVA
 * ========================================================= */
static void calc_bep_singolo(void) {
    set_title("11.1 BEP SINGOLO PRODOTTO");
    ctx_clear();
    double cf = 0, rf = 0, p = 0, cv = 0;
    if (!ask("Costi fissi CF (es. a+b)", 0.0, &cf)) return;
    if (!ask("Ricavi fissi RF (es. a+b) [0]", 0.0, &rf)) return;
    if (!ask("Prezzo vendita (p)", 0.0, &p)) return;
    if (!ask("Costo var. unit. (cv) [0]", 0.0, &cv)) return;
    double mc = p - cv;
    res_clear();
    if (fabs(mc) > 1e-9) {
        double bep = (cf - rf) / mc;
        res_kv("mc = p - cv:", mc, 3);
        res_kv("BEP (unita'):", bep, 3);
        char b_ecc[LINE_LEN];
        snprintf(b_ecc, sizeof(b_ecc), "BEP (eccesso):          %ld", r_ceil(bep));
        res_line(1, b_ecc);
        res_kv("Ricavi di pareggio:", p * bep + rf, 2);

        double q = 0;
        bool has_q = false;
        if (!ask_opt("Quantita' q per profitto/LO", &q, &has_q)) return;
        if (has_q && fabs(q) > 1e-9) {
            double prof = (p - cv) * q + rf - cf;
            res_kv("Profitto in q:", prof, 2);
            res_kv("Margine sicurezza:", (q - bep) / q, 3);
            if (fabs(prof) > 1e-9) {
                res_kv("Leva Operativa LO:", (mc * q) / prof, 3);
            }
        }
    }
    ui_show_results();
}

static void calc_bep_saturazione(void) {
    set_title("11.2 BEP/LO CON SATURAZIONE");
    ctx_clear();
    double cap = 0, n_ev = 1.0, sat = 0, cf = 0, rf = 0, cv = 0, p = 0;
    if (!ask("Capienza C (posti/unita')", 0.0, &cap)) return;
    if (!ask("N. partite/turni/anno [1]", 1.0, &n_ev)) return;
    if (!ask("Saturazione attuale (%)", 0.0, &sat)) return;
    sat /= 100.0;
    if (!ask("Costi fissi CF (es. fit+stip)", 0.0, &cf)) return;
    if (!ask("Ricavi fissi RF (es. spon+tv) [0]", 0.0, &rf)) return;
    if (!ask("Costo var. unit. cv [0]", 0.0, &cv)) return;
    if (!ask("Prezzo biglietto/unit. p", 0.0, &p)) return;

    double q0 = cap * n_ev * sat;
    double p_bep = (fabs(q0) > 1e-9) ? (((cf - rf) / q0) + cv) : 0.0;
    double mc = p - cv;
    double bep = (fabs(mc) > 1e-9) ? ((cf - rf) / mc) : 0.0;
    double prof0 = mc * q0 + rf - cf;
    double lo = (fabs(prof0) > 1e-9) ? ((mc * q0) / prof0) : 0.0;
    double dq_rel = (fabs(sat) > 1e-9) ? ((1.0 - sat) / sat) : 0.0;
    double dprof_100 = lo * dq_rel;

    res_clear();
    res_kv("q attuale:", q0, 0);
    char line[LINE_LEN], b2[16], b3[16];
    fmt_dec(b2, sizeof(b2), p_bep, 2);
    fmt_dec(b3, sizeof(b3), p_bep, 3);
    snprintf(line, sizeof(line), "Prezzo pareggio: %s (%s)", b2, b3);
    res_line(1, line);
    snprintf(line, sizeof(line), "BEP (spett./u):  %ld", r_ceil(bep));
    res_line(1, line);
    res_kv("Leva Operativa LO:", lo, 3);
    res_show_pct("Incr. profitto al 100%", dprof_100);
    ui_show_results();
}

static void calc_bep_mix(void) {
    set_title("11.3 BEP MULTIPRODOTTO (MIX)");
    ctx_clear();
    double cf = 0, rf = 0, pa = 0, cva = 0, pb = 0, cvb = 0, mix_b = 0;
    if (!ask("Costi fissi CF (es. a+b)", 0.0, &cf)) return;
    if (!ask("Ricavi fissi RF [0]", 0.0, &rf)) return;
    if (!ask("Prezzo A", 0.0, &pa)) return;
    if (!ask("Costo var. A [0]", 0.0, &cva)) return;
    if (!ask("Prezzo B", 0.0, &pb)) return;
    if (!ask("Costo var. B [0]", 0.0, &cvb)) return;
    if (!ask("Quota B nel mix (%)", 0.0, &mix_b)) return;
    mix_b /= 100.0;
    double mix_a = 1.0 - mix_b;
    double mc_mix = (pa - cva) * mix_a + (pb - cvb) * mix_b;
    res_clear();
    if (fabs(mc_mix) > 1e-9) {
        double bep_tot = (cf - rf) / mc_mix;
        res_kv("mc medio ponderato:", mc_mix, 3);
        res_kv("BEP totale (u):", bep_tot, 3);
        res_kv("BEP prodotto A (u):", bep_tot * mix_a, 3);
        res_kv("BEP prodotto B (u):", bep_tot * mix_b, 3);
    }
    ui_show_results();
}

static void calc_indifferenza(void) {
    set_title("11.4 INDIFFERENZA 2 TECN.");
    ctx_clear();
    double cf1 = 0, cv1 = 0, cf2 = 0, cv2 = 0;
    if (!ask("Tecnologia 1: CF1", 0.0, &cf1)) return;
    if (!ask("Tecnologia 1: cv1", 0.0, &cv1)) return;
    if (!ask("Tecnologia 2: CF2", 0.0, &cf2)) return;
    if (!ask("Tecnologia 2: cv2", 0.0, &cv2)) return;
    res_clear();
    if (fabs(cv2 - cv1) > 1e-9) {
        double q_star = (cf1 - cf2) / (cv2 - cv1);
        res_show_num("Quantita' indifferenza q*", q_star);
        double p = 0;
        bool has_p = false;
        if (!ask_opt("Prezzo p per fatturato", &p, &has_p)) return;
        if (has_p) {
            double rf = 0;
            if (!ask("Ricavi fissi RF [0]", 0.0, &rf)) return;
            res_show_num("Ricavi indifferenza R*", p * q_star + rf);
        }
    }
    ui_show_results();
}

static void calc_leva_op(void) {
    set_title("11.5 LEVA OPERATIVA (LO)");
    ctx_clear();
    double p = 0, cv = 0, cf = 0, rf = 0, q0 = 0;
    if (!ask("Prezzo di vendita (p)", 0.0, &p)) return;
    if (!ask("Costo var. unit. (cv) [0]", 0.0, &cv)) return;
    if (!ask("Costi fissi CF (es. a+b)", 0.0, &cf)) return;
    if (!ask("Ricavi fissi RF [0]", 0.0, &rf)) return;
    if (!ask("Quantita' attuale q0", 0.0, &q0)) return;
    double mc_tot = (p - cv) * q0;
    double prof = mc_tot + rf - cf;
    res_clear();
    if (fabs(prof) > 1e-9) {
        double lo = mc_tot / prof;
        res_show_num("Leva Operativa (LO)", lo);
        double dv = 0;
        bool has_dv = false;
        if (!ask_opt("Var. vendite prevista (%)", &dv, &has_dv)) return;
        if (has_dv) {
            double dp = lo * (dv / 100.0);
            res_show_pct("Incremento profitto", dp);
            res_show_num("Nuovo profitto", prof * (1.0 + dp));
        }
    }
    ui_show_results();
}

static void menu_bep(void) {
    static int idx = 0;
    static const char *const items[] = {
        "1. BEP singolo prodotto",
        "2. BEP/LO con Saturazione",
        "3. BEP multiprodotto (mix)",
        "4. Punto indifferenza (q*)",
        "5. Leva Operativa (LO)"
    };
    while (1) {
        int sc = ui_menu("11. BEP E LEVA OPERATIVA", items, 5, &idx);
        if (sc < 0) break;
        if (sc == 0) calc_bep_singolo();
        else if (sc == 1) calc_bep_saturazione();
        else if (sc == 2) calc_bep_mix();
        else if (sc == 3) calc_indifferenza();
        else if (sc == 4) calc_leva_op();
    }
}

/* =========================================================
 * ENTRY POINT PRINCIPALE
 * ========================================================= */
int main(void) {
    static int main_idx = 0;
    static const char *const folders[] = {
        "1. Conto Economico (CE + Date)",
        "2. CE a Valore Aggiunto",
        "3. SP Attivo (anno i)",
        "4. SP Passivo (anno i)",
        "5. Riclassificazione SP",
        "6. Margini e Liquidita'",
        "7. Composizione e Struttura",
        "8. Rotazioni, Giorni e Cicli",
        "9. Redditivita' ROS ROI ROA ROE ROD",
        "10. Leva Finanziaria (ROE/i)",
        "11. BEP e Leva Operativa"
    };

    while (1) {
        int sc = ui_menu("ANALISI DI BILANCIO", folders, 11, &main_idx);
        if (sc < 0) {
            /* EXIT nel menu principale: torna al MENU OS della Casio */
            break;
        }
        switch (sc) {
            case 0: menu_ce(); break;
            case 1: menu_ce_va(); break;
            case 2: menu_sp_att(); break;
            case 3: menu_sp_pass(); break;
            case 4: menu_ricl(); break;
            case 5: menu_margini(); break;
            case 6: menu_struttura(); break;
            case 7: menu_cicli(); break;
            case 8: menu_redditivita(); break;
            case 9: menu_leva_fin(); break;
            case 10: menu_bep(); break;
        }
    }
    return 0;
}
