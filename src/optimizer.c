/* optimizer.c - بونص 5: تحسين الـ 3AC (Lecture 6) ، ومفسّر صغير بيشغّل الـ 3AC
 *
 * بنكرر 5 خطوات لحد ما مايبقاش فيه أي تغيير:
 *   propagate : constant propagation   x = 5 ; y = x + 1      ->  y = 5 + 1
 *               copy propagation       t2 = t1 ; t3 = t2 * d  ->  t3 = t1 * d
 *   cse       : common sub-expression  t1 = b * c ; t2 = b * c   ->  t2 = t1
 *   fold      : constant folding       y = 5 + 1              ->  y = 6
 *               وكمان ifFalse على ثابت: لو صح تتشال ، لو غلط تبقى goto
 *   simplify  : algebraic simplification   x+0  x-0  x*1  x/1  ->  x   و   x*0  ->  0
 *               strength reduction         x * 2  ->  x + x   (الجمع أرخص من الضرب)
 *   eliminate : dead-code elimination: temp محدش بيستخدمه ، x = x ، label محدش بيروح له ،
 *               كود بعد goto مابيتوصلش له ، jump للسطر اللي بعده على طول
 * المعلومات اللي بنعمل بيها propagation و cse بتتمسح عند كل label وكل jump ،
 * عشان مانشيلش قيمة لف الـ loop أو من فرع لفرع (كده بنشتغل جوه الـ basic block بس).
 * ponytail: مفيش code movement (نقل كود برة الـ loop): محتاج تحليل للـ loops ، يتضاف لو اتطلب.
 */
#include <stdlib.h>
#include <string.h>
#include "compiler.h"

Quad opt[MAX_QUADS]; int nopt;
char opt_log[MAX_LOG][TEXT_LEN]; int nlog;

/* بنسجّل كل تغيير: نوع التحسين ، التعليمة قبل ، وبعد (NULL = اتشالت) */
static void log_change(const char *technique, const char *before, const Quad *after)
{
    char now[TEXT_LEN] = "(removed)";
    if (after) quad_to_text(after, now);
    if (nlog < MAX_LOG)
        snprintf(opt_log[nlog++], TEXT_LEN, "%-25s %-28s =>  %s", technique, before, now);
}

/* التعليمات اللي بتكتب قيمة في dst (كل حاجة ماعدا label و goto و ifFalse) */
static int defines(const Quad *q)
{
    return !same(q->op, "label") && !same(q->op, "goto") && !same(q->op, "iffalse");
}

/* عملية بين معاملين: + - * / % < > <= >= == != */
static int is_binary(const char *op) { return strchr("+-*/%<>!", op[0]) || same(op, "=="); }

static int is_float_const(const char *s) { return strpbrk(s, ".e") != NULL; }

/* هل الثابت ده قيمته v؟ (0 و 0.0 الاتنين صفر) */
static int const_is(const char *s, double v) { return is_const(s) && strtod(s, NULL) == v; }

/* ---------------- حساب قيمة ثابتة زي C بالظبط ---------------- */

/* cmp: سالب لو x أصغر ، صفر لو زي بعض ، موجب لو x أكبر */
static int relation(const char *op, int cmp)
{
    if (same(op, "<"))  return cmp < 0;
    if (same(op, ">"))  return cmp > 0;
    if (same(op, "<=")) return cmp <= 0;
    if (same(op, ">=")) return cmp >= 0;
    if (same(op, "==")) return cmp == 0;
    return cmp != 0;                           /* != */
}

/* a op b ، والنتيجة نص. (اللي بينادي بيتأكد إن مفيش قسمة على صفر) */
static void evaluate(const char *op, const char *a, const char *b, char *result)
{
    if (!is_float_const(a) && !is_float_const(b)) {      /* int مع int: حساب صحيح */
        long long x = strtoll(a, NULL, 10), y = strtoll(b, NULL, 10), r;
        if      (same(op, "+")) r = x + y;
        else if (same(op, "-")) r = x - y;
        else if (same(op, "*")) r = x * y;
        else if (same(op, "/")) r = x / y;    /* C بتقطع ناحية الصفر: 7 / 2 = 3 و -7 / 2 = -3 */
        else if (same(op, "%")) r = x % y;
        else r = relation(op, (x > y) - (x < y));
        sprintf(result, "%lld", r);
    } else {                                             /* فيه float */
        double x = strtod(a, NULL), y = strtod(b, NULL);
        if      (same(op, "+")) format_float(x + y, result);
        else if (same(op, "-")) format_float(x - y, result);
        else if (same(op, "*")) format_float(x * y, result);
        else if (same(op, "/")) format_float(x / y, result);
        else sprintf(result, "%d", relation(op, (x > y) - (x < y)));   /* % مع float ممنوعة دلاليًا */
    }
}

/* 5 -> -5 و -2.5 -> 2.5 */
static void negate(char *v)
{
    if (is_float_const(v)) format_float(-strtod(v, NULL), v);
    else sprintf(v, "%lld", -strtoll(v, NULL, 10));
}

/* ---------------- 1) constant propagation و copy propagation ---------------- */
#define MAX_FACTS 500
static char fact_name[MAX_FACTS][NAME_LEN];    /* المتغير ... */
static char fact_value[MAX_FACTS][NAME_LEN];   /* ... قيمته المعروفة: ثابت أو اسم متغير تاني */
static int nfacts;

static int propagate(void)
{
    int changed = 0;
    nfacts = 0;
    for (int i = 0; i < nopt; i++) {
        Quad *q = &opt[i];
        if (same(q->op, "label")) {            /* ممكن نيجي هنا من jump: ننسى كل حاجة */
            nfacts = 0;
            continue;
        }
        char *operand[2] = {q->a, q->b};
        for (int k = 0; k < 2; k++)
            for (int f = 0; f < nfacts; f++)
                if (operand[k][0] && same(operand[k], fact_name[f])) {
                    char before[TEXT_LEN];
                    quad_to_text(q, before);
                    strcpy(operand[k], fact_value[f]);
                    log_change(is_const(fact_value[f]) ? "constant propagation" : "copy propagation", before, q);
                    changed = 1;
                    break;
                }
        if (same(q->op, "goto") || same(q->op, "iffalse")) {
            nfacts = 0;
        } else if (defines(q)) {
            /* dst اتغير: ننسى قيمته القديمة ، وننسى أي متغير كان نسخة منه */
            int w = 0;
            for (int f = 0; f < nfacts; f++)
                if (!same(fact_name[f], q->dst) && !same(fact_value[f], q->dst)) {
                    if (w != f) {               /* strcpy من الحاجة لنفسها ممنوع في C */
                        strcpy(fact_name[w], fact_name[f]);
                        strcpy(fact_value[w], fact_value[f]);
                    }
                    w++;
                }
            nfacts = w;
            if (same(q->op, "=") && !same(q->a, q->dst) && nfacts < MAX_FACTS) {   /* x = a : بقينا عارفين x */
                strcpy(fact_name[nfacts], q->dst);
                strcpy(fact_value[nfacts], q->a);
                nfacts++;
            }
        }
    }
    return changed;
}

/* ---------------- 2) common sub-expression elimination ----------------
 * لو نفس العملية بنفس المعاملات اتحسبت قبل كده في نفس الـ basic block ، ومحدش غيّر المعاملات
 * ولا النتيجة من ساعتها ، بنستخدم النتيجة القديمة بدل ما نحسبها تاني.
 * + و * و == و != تبديلية (commutative): a + b زي b + a.
 * زي المحاضرة: السالب (minus) مابنعملهوش ، لأن حسابه تاني رخيص. */
static Quad avail[MAX_FACTS];   /* العمليات اللي نتيجتها لسه صالحة */
static int navail;

static int same_expression(const Quad *x, const Quad *y)
{
    if (!same(x->op, y->op)) return 0;
    if (same(x->a, y->a) && same(x->b, y->b)) return 1;
    int commutative = same(x->op, "+") || same(x->op, "*") || same(x->op, "==") || same(x->op, "!=");
    return commutative && same(x->a, y->b) && same(x->b, y->a);
}

static int cse(void)
{
    int changed = 0;
    navail = 0;
    for (int i = 0; i < nopt; i++) {
        Quad *q = &opt[i];
        if (!defines(q)) {                     /* label أو jump: بداية basic block جديد */
            navail = 0;
            continue;
        }
        if (is_binary(q->op))
            for (int k = 0; k < navail; k++)
                if (same_expression(&avail[k], q)) {
                    char before[TEXT_LEN];
                    quad_to_text(q, before);
                    strcpy(q->op, "=");
                    strcpy(q->a, avail[k].dst);
                    q->b[0] = '\0';
                    log_change("common sub-expression", before, q);
                    changed = 1;
                    break;
                }
        /* dst اتغير: أي عملية بتقرا منه أو نتيجتها فيه مابقتش صالحة */
        int w = 0;
        for (int k = 0; k < navail; k++)
            if (!same(avail[k].a, q->dst) && !same(avail[k].b, q->dst) && !same(avail[k].dst, q->dst))
                avail[w++] = avail[k];
        navail = w;
        if (is_binary(q->op) && !same(q->a, q->dst) && !same(q->b, q->dst) && navail < MAX_FACTS)
            avail[navail++] = *q;
    }
    return changed;
}

/* ---------------- 3) constant folding ---------------- */
static int fold(void)
{
    int changed = 0, w = 0;
    for (int i = 0; i < nopt; i++) {
        Quad q = opt[i];
        char before[TEXT_LEN];
        quad_to_text(&q, before);
        if (is_binary(q.op) && is_const(q.a) && is_const(q.b)
            && !((same(q.op, "/") || same(q.op, "%")) && const_is(q.b, 0))) {
            char r[NAME_LEN];
            evaluate(q.op, q.a, q.b, r);       /* 4 * 8  ->  32 */
            strcpy(q.op, "=");
            strcpy(q.a, r);
            q.b[0] = '\0';
        } else if (same(q.op, "minus") && is_const(q.a)) {
            negate(q.a);
            strcpy(q.op, "=");
        } else if (same(q.op, "inttofloat") && is_const(q.a)) {
            format_float(strtod(q.a, NULL), q.a);
            strcpy(q.op, "=");
        } else if (same(q.op, "iffalse") && is_const(q.a)) {
            if (!const_is(q.a, 0)) {           /* الشرط دايمًا صح: الـ jump عمره ما هيحصل ، نشيلها */
                log_change("constant folding", before, NULL);
                changed = 1;
                continue;
            }
            strcpy(q.op, "goto");              /* الشرط دايمًا غلط: الـ jump هيحصل دايمًا */
            q.a[0] = '\0';
        } else {
            opt[w++] = q;                      /* مفيش تغيير */
            continue;
        }
        log_change("constant folding", before, &q);
        changed = 1;
        opt[w++] = q;
    }
    nopt = w;
    return changed;
}

/* ---------------- 4) algebraic simplification و strength reduction ---------------- */
static int simplify(void)
{
    int changed = 0;
    for (int i = 0; i < nopt; i++) {
        Quad *q = &opt[i];
        char before[TEXT_LEN], x[NAME_LEN];
        quad_to_text(q, before);

        if (same(q->op, "*") && (const_is(q->a, 2) || const_is(q->b, 2))) {   /* x * 2 -> x + x */
            strcpy(x, const_is(q->a, 2) ? q->b : q->a);
            strcpy(q->op, "+");
            strcpy(q->a, x);
            strcpy(q->b, x);
            log_change("strength reduction", before, q);
            changed = 1;
            continue;
        }

        int zero_a = const_is(q->a, 0), zero_b = const_is(q->b, 0);
        int one_a = const_is(q->a, 1), one_b = const_is(q->b, 1);
        const char *keep;
        if      (same(q->op, "+") && (zero_a || zero_b)) keep = zero_a ? q->b : q->a;   /* x + 0 = x */
        else if (same(q->op, "-") && zero_b)             keep = q->a;                   /* x - 0 = x */
        else if (same(q->op, "*") && (zero_a || zero_b)) keep = zero_a ? q->a : q->b;   /* x * 0 = 0 (الصفر نفسه: 0 أو 0.0) */
        else if (same(q->op, "*") && (one_a || one_b))   keep = one_a ? q->b : q->a;    /* x * 1 = x */
        else if (same(q->op, "/") && one_b)              keep = q->a;                   /* x / 1 = x */
        else continue;
        strcpy(x, keep);
        strcpy(q->op, "=");
        strcpy(q->a, x);
        q->b[0] = '\0';
        log_change("algebraic simplification", before, q);
        changed = 1;
    }
    return changed;
}

/* ---------------- 5) dead-code elimination ---------------- */
static Quad in[MAX_QUADS];   /* نسخة من الكود قبل الخطوة دي (عشان بنكتب فوق opt وإحنا ماشيين) */

/* هل حد بيقرا الاسم ده؟   ponytail: بحث خطي O(n²) ، كفاية للبرامج الصغيرة */
static int is_used(const char *name, int n)
{
    for (int i = 0; i < n; i++)
        if (same(in[i].a, name) || same(in[i].b, name)) return 1;
    return 0;
}

/* هل فيه goto أو ifFalse بيروح للـ label ده؟ */
static int is_target(const char *label, int n)
{
    for (int i = 0; i < n; i++)
        if ((same(in[i].op, "goto") || same(in[i].op, "iffalse")) && same(in[i].dst, label)) return 1;
    return 0;
}

static int eliminate(void)
{
    int n = nopt, changed = 0, w = 0, reachable = 1;
    memcpy(in, opt, n * sizeof(Quad));
    for (int i = 0; i < n; i++) {
        Quad *q = &in[i];
        Quad *next = (i + 1 < n) ? &in[i + 1] : NULL;
        int is_label = same(q->op, "label");
        int is_jump = same(q->op, "goto") || same(q->op, "iffalse");
        if (is_label && is_target(q->dst, n)) reachable = 1;      /* حد بيعمل jump هنا: الكود ده بيتوصل له */

        int dead = !reachable                                         /* بعد goto ومحدش بيعمل jump له */
            || (is_label && !is_target(q->dst, n))                    /* label محدش بيروح له */
            || (same(q->op, "=") && same(q->a, q->dst))               /* x = x */
            || (defines(q) && is_temp(q->dst) && !is_used(q->dst, n)) /* temp محدش بيستخدمه */
            || (is_jump && next && same(next->op, "label") && same(next->dst, q->dst));   /* jump للسطر اللي بعده */

        if (dead) {
            char text[TEXT_LEN];
            quad_to_text(q, text);
            log_change("dead-code elimination", text, NULL);
            changed = 1;
            continue;
        }
        opt[w++] = *q;
        if (same(q->op, "goto")) reachable = 0;
    }
    nopt = w;
    return changed;
}

/* ---------------- نكرر الخطوات لحد ما مايبقاش فيه تغيير ---------------- */
void optimize(void)
{
    memcpy(opt, tac, ntac * sizeof(Quad));
    nopt = ntac;
    nlog = 0;
    int changed = 1;
    while (changed) {
        int c1 = propagate();
        int c2 = cse();
        int c3 = fold();
        int c4 = simplify();
        int c5 = eliminate();
        changed = c1 || c2 || c3 || c4 || c5;
    }
}

/* ---------------- المفسّر: بيشغّل الـ 3AC ويرجّع القيم النهائية للمتغيرات ----------------
 * بنشغّله على الكود قبل التحسين وبعده: لو النتايج زي بعض يبقى التحسين ماغيّرش معنى البرنامج.
 * الـ temps بتتشال من النتيجة. بيرجّع 0 تمام ، 1 لو عدّى مليون خطوة (loop مابيخلصش) ، 2 لو قسمة على صفر */

const char *find_value(const Values *vars, const char *name)
{
    for (int i = 0; i < vars->n; i++)
        if (same(vars->name[i], name)) return vars->value[i];
    return NULL;
}

static void set_value(Values *vars, const char *name, const char *value)
{
    for (int i = 0; i < vars->n; i++)
        if (same(vars->name[i], name)) {
            strcpy(vars->value[i], value);
            return;
        }
    if (vars->n >= MAX_VARS) too_big("variables");
    strcpy(vars->name[vars->n], name);
    strcpy(vars->value[vars->n], value);
    vars->n++;
}

/* قيمة المعامل: الثابت زي ما هو ، والمتغير من الذاكرة (أول مرة = 0) */
static void value_of(const Values *vars, const char *x, char *buf)
{
    const char *v = is_const(x) ? x : find_value(vars, x);
    strcpy(buf, v ? v : (x[0] ? "0" : ""));
}

static int find_label(const Quad *code, int n, const char *label)
{
    for (int i = 0; i < n; i++)
        if (same(code[i].op, "label") && same(code[i].dst, label)) return i;
    return n;
}

int run_tac(const Quad *code, int n, Values *vars)
{
    vars->n = 0;
    long steps = 0;
    for (int pc = 0; pc < n; ) {
        if (++steps > 1000000) return 1;
        const Quad *q = &code[pc++];
        char a[NAME_LEN], b[NAME_LEN], r[NAME_LEN];
        value_of(vars, q->a, a);
        value_of(vars, q->b, b);
        if (same(q->op, "label")) continue;
        if (same(q->op, "goto")) pc = find_label(code, n, q->dst);
        else if (same(q->op, "iffalse")) { if (const_is(a, 0)) pc = find_label(code, n, q->dst); }
        else if (same(q->op, "=")) set_value(vars, q->dst, a);
        else if (same(q->op, "minus")) { negate(a); set_value(vars, q->dst, a); }
        else if (same(q->op, "inttofloat")) { format_float(strtod(a, NULL), r); set_value(vars, q->dst, r); }
        else {
            if ((same(q->op, "/") || same(q->op, "%")) && const_is(b, 0)) return 2;
            evaluate(q->op, a, b, r);
            set_value(vars, q->dst, r);
        }
    }
    int w = 0;                                  /* نشيل الـ temps */
    for (int i = 0; i < vars->n; i++)
        if (!is_temp(vars->name[i])) {
            if (w != i) {                       /* strcpy من الحاجة لنفسها ممنوع في C */
                strcpy(vars->name[w], vars->name[i]);
                strcpy(vars->value[w], vars->value[i]);
            }
            w++;
        }
    vars->n = w;
    return 0;
}

/* نفس المتغيرات بنفس القيم؟ (الترتيب مش مهم) */
int same_values(const Values *x, const Values *y)
{
    if (x->n != y->n) return 0;
    for (int i = 0; i < x->n; i++) {
        const char *v = find_value(y, x->name[i]);
        if (v == NULL || !same(v, x->value[i])) return 0;
    }
    return 1;
}
