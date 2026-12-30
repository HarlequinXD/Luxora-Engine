/* Luxora Editor: tags and layers. They're different things to the game (a tag is for finding an object, a layer for what
 * it collides with) but one thing to use: a list each on Project Settings > Tags & Layers, a drop-down each in the
 * Inspector, and a button beside every graph field that takes one. The same code does both, so they can't drift apart. */
#include "editor.h"

enum { TAGS, LAYERS };
#define LIST_MAX (LX_TAGS_MAX + LX_LAYER_COUNT)
#define NAME_CAP 32
static const char *const k_one[2] = {"tag", "layer"}, *const k_One[2] = {"Tag", "Layer"};

/* a list's rows: a tag's slot in the project's list, or a layer's number */
static char *name_of(int what, int i) { return what == TAGS ? ED.project.tags.name[i] : ED.project.layers.name[i]; }
static int slots(int what) { return what == TAGS ? LX_TAGS_MAX : LX_LAYER_COUNT; }
static int used_by(int what, int i) {   /* objects of the open scene */
    int n = 0;
    for (int k = 0; ED.scene && k < lx_scene_entity_count(ED.scene); k++) {
        LxEntity e = lx_scene_entity_at(ED.scene, k);
        if (lx_entity_generated(ED.scene, e)) continue;
        n += what == TAGS ? name_of(TAGS, i)[0] && !strcmp(lx_entity_tag(ED.scene, e), name_of(TAGS, i)) : lx_entity_layer(ED.scene, e) == i;
    }
    return n;
}
static void save_lists(void) {
    *lx_layers() = ED.project.layers;
    if (ED.has_project) lx_project_save(&ED.project);
}
/* spaces off the ends, and no commas: a graph's list of layers has those between them */
static void tidy_name(char *s) {
    char t[NAME_CAP];
    int n = 0;
    while (*s == ' ' && s[1]) memmove(s, s + 1, strlen(s));
    for (int i = 0; s[i] && n < NAME_CAP - 1; i++) if (s[i] != ',') t[n++] = s[i];
    while (n && t[n - 1] == ' ') n--;
    t[n] = 0;
    lx_strcpy(s, NAME_CAP, t);
}
static int find(int what, const char *name) {
    for (int i = 0; i < slots(what); i++) if (name_of(what, i)[0] && !strcmp(name_of(what, i), name)) return i;
    return -1;
}
/* a new one: its slot, or -1 after saying why not */
static int add_name(int what, const char *text) {
    char s[NAME_CAP];
    lx_strcpy(s, sizeof s, text);
    tidy_name(s);
    if (!s[0]) return -1;
    if (what == TAGS && !strcmp(s, "Untagged")) return -1;
    int i = find(what, s);
    if (i >= 0) return i;
    for (i = what == LAYERS; i < slots(what) && (name_of(what, i)[0] || (what == LAYERS && used_by(LAYERS, i))); i++) {}
    if (i >= slots(what)) { ui_notify(ED.ui, "That's as many %ss as a project can have (%d)", k_one[what], slots(what)); return -1; }
    lx_strcpy(name_of(what, i), NAME_CAP, s);
    save_lists();
    return i;
}

/* a scene can bring tags the list hasn't got (from another project, a template or a script): they join it */
void ed_tags_learn(void) {
    for (int k = 0; ED.scene && k < lx_scene_entity_count(ED.scene); k++) {
        const char *t = lx_entity_tag(ED.scene, lx_scene_entity_at(ED.scene, k));
        if (!t || !t[0] || find(TAGS, t) >= 0) continue;
        for (int i = 0; i < LX_TAGS_MAX; i++)
            if (!name_of(TAGS, i)[0]) { lx_strcpy(name_of(TAGS, i), NAME_CAP, t); break; }
    }
}

/* ================================================================ the Inspector's two drop-downs */
typedef struct Pick {
    char text[LIST_MAX][NAME_CAP + 8];
    const char *ptr[LIST_MAX];
    int slot[LIST_MAX], n, now;
} Pick;
static Pick g_pick[2];
static LxEntity g_add_to;
enum { P_NONE = -1, P_ADD = -2, P_EDIT = -3 };

static void pick_put(Pick *p, const char *text, int slot, bool now) {
    if (p->n >= LIST_MAX) return;
    lx_strcpy(p->text[p->n], sizeof p->text[0], text);
    p->ptr[p->n] = p->text[p->n];
    p->slot[p->n] = slot;
    if (now) p->now = p->n;
    p->n++;
}
static void give(int what, LxEntity e, int slot) {
    if (!ED.scene || !lx_entity_valid(ED.scene, e)) return;
    if (what == TAGS) lx_entity_set_tag(ED.scene, e, slot == P_NONE ? "" : name_of(TAGS, slot));
    else lx_entity_set_layer(ED.scene, e, slot);
    ed_mark_changed();
    ed_commit();
}
static void added(int what, const char *text) {
    int i = add_name(what, text);
    if (i >= 0) give(what, g_add_to, i);
    ED.inspector_dirty = true;
}
static void tag_added(const char *text) { added(TAGS, text); }
static void layer_added(const char *text) { added(LAYERS, text); }
static void picked(UiNode *n) {
    int what = (int)n->tag;
    Pick *p = &g_pick[what];
    int slot = p->now >= 0 && p->now < p->n ? p->slot[p->now] : P_EDIT;
    ED.inspector_dirty = true;   /* and the drop-down shows what the object has again */
    if (slot == P_EDIT) { ed_project_settings(ED_SETTINGS_TAGS); return; }
    if (slot == P_ADD) {
        g_add_to = ED.selected;
        ed_prompt(what == TAGS ? "Add Tag" : "Add Layer", "Name", "", what == TAGS ? tag_added : layer_added);
        return;
    }
    give(what, ED.selected, slot);
}
static UiNode *picker(UiNode *row, LxEntity e, int what) {
    Pick *p = &g_pick[what];
    p->n = p->now = 0;
    const char *tag = lx_entity_tag(ED.scene, e);
    int layer = lx_entity_layer(ED.scene, e);
    if (what == TAGS) pick_put(p, "Untagged", P_NONE, true);
    for (int i = 0; i < slots(what); i++) {
        bool now = what == TAGS ? name_of(TAGS, i)[0] && !strcmp(name_of(TAGS, i), tag) : i == layer;
        if (what == TAGS ? name_of(TAGS, i)[0] != 0 : i == 0 || lx_layer_named(i) || now) pick_put(p, what == TAGS ? name_of(TAGS, i) : lx_layer_name(i), i, now);
    }
    pick_put(p, what == TAGS ? "Add Tag..." : "Add Layer...", P_ADD, false);
    pick_put(p, what == TAGS ? "Edit Tags..." : "Edit Layers...", P_EDIT, false);
    UiNode *d = ui_dropdown(ED.ui, row, &p->now, p->ptr, p->n);
    d->grow = 1;
    d->h = 22;
    d->tag = what;
    d->on_change = picked;
    return d;
}
void ed_tag_layer_row(UiNode *body, LxEntity e) {
    const char *tag = lx_entity_tag(ED.scene, e);
    if (tag[0] && find(TAGS, tag) < 0) ed_tags_learn();
    UiNode *row = ui_box(ED.ui, body, UI_ROW);
    row->h = 24;
    row->gap = 6;
    row->cross_align = UI_ALIGN_CENTER;
    ui_pad(row, 12, 0, 10, 0);
    for (int what = 0; what < 2; what++) {
        UiNode *l = ui_label(ED.ui, row, k_One[what]);
        l->w = what == TAGS ? 28 : 38;
        l->fg = ui_theme(ED.ui)->text_dim;
        UiNode *d = picker(row, e, what);
        lx_strcpy(d->tooltip, sizeof d->tooltip, what == TAGS ? "What this object is, for scripts and graphs to find it by: Player, Enemy, Pickup"
                                                              : "What this object collides with, and which raycasts find it");
    }
}

/* ================================================================ beside a graph's text field */
static UiNode *g_field;     /* the field being filled in */
static bool g_several;      /* it takes a list: "Ground, Props" */
static bool in_list(const char *list, const char *name) {
    size_t n = strlen(name);
    for (const char *p = list; *p;) {
        while (*p == ' ' || *p == ',') p++;
        const char *e = strchr(p, ',');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        while (l && p[l - 1] == ' ') l--;
        if (l == n && !strncmp(p, name, n)) return true;
        if (!e) break;
        p = e + 1;
    }
    return false;
}
static void field_set(const char *text) {
    if (!g_field || !g_field->s) return;
    lx_strcpy(g_field->s, (size_t)g_field->s_cap, text);
    if (g_field->on_change) g_field->on_change(g_field);
}
static void field_pick(UiNode *it) {
    int what = (int)it->tag / 1000, i = (int)it->tag % 1000;
    if (!g_field || !g_field->s) return;
    if (i == 999) { field_set(""); return; }
    if (!g_several) { field_set(name_of(what, i)); return; }
    /* one of several: in if it was out, out if it was in */
    char out[256] = "";
    bool had = in_list(g_field->s, name_of(what, i));
    for (int k = 0; k < slots(what); k++) {
        const char *nm = name_of(what, k);
        if (!nm[0] || (k == i ? had : !in_list(g_field->s, nm))) continue;
        size_t l = strlen(out);
        if (l + strlen(nm) + 3 >= sizeof out || (int)(l + strlen(nm) + 3) >= g_field->s_cap) break;
        snprintf(out + l, sizeof out - l, "%s%s", l ? ", " : "", nm);
    }
    field_set(out);
}
static void field_edit(UiNode *n) { LX_UNUSED(n); ed_project_settings(ED_SETTINGS_TAGS); }
static void field_menu(UiNode *b) {
    int what = (int)b->tag & 1;
    g_field = b->user;
    ui_track(&g_field);
    g_several = ((int)b->tag & 2) != 0;
    UiNode *p = ui_popup(ED.ui, b->x + b->cw - 200 * ui_scale(ED.ui), b->y + b->ch + 2, 200);
    if (!p || !g_field) return;
    ed_tags_learn();
    UiNode *it = ui_menu_item(ED.ui, p, what == TAGS ? "Any (empty)" : "Every layer (empty)", NULL, field_pick);
    it->tag = what * 1000 + 999;
    if (!g_field->s[0]) it->icon = UI_ICON_CHECK;
    int n = 1;
    for (int i = 0; i < slots(what); i++) {
        if (!name_of(what, i)[0]) continue;
        it = ui_menu_item(ED.ui, p, name_of(what, i), NULL, field_pick);
        it->tag = what * 1000 + i;
        if (g_several ? in_list(g_field->s, name_of(what, i)) : !strcmp(g_field->s, name_of(what, i))) it->icon = UI_ICON_CHECK;
        n++;
    }
    ui_menu_separator(ED.ui, p);
    ui_menu_item(ED.ui, p, "Edit Tags & Layers...", NULL, field_edit);
    if (n > 15) { p->h = 16 * 27 + 8; p->scroll = true; }
}
/* a list button after a text field, when what the field is called says it takes a tag or a layer */
void ed_tag_layer_button(UiNode *row, UiNode *field, const char *param) {
    bool tag = !strncmp(param, "Tag", 3) || strstr(param, " Tag") != NULL, layer = !strcmp(param, "Layer"), layers = !strcmp(param, "Layers");
    if (!tag && !layer && !layers) return;
    UiNode *b = ui_icon_button(ED.ui, row, UI_ICON_LIST, tag ? "Pick a tag" : layers ? "Pick layers (as many as you like)" : "Pick a layer", field_menu);
    b->w = 22;
    b->h = 22;
    b->tag = (tag ? TAGS : LAYERS) | (layers ? 2 : 0);
    b->user = field;
}

/* smoke test: what choosing an entry of a drop-down by its text does */
bool ed_tags_test_pick(int what, const char *text) {
    for (int i = 0; i < g_pick[what].n; i++)
        if (!strcmp(g_pick[what].text[i], text)) {
            UiNode n;
            memset(&n, 0, sizeof n);
            n.tag = what;
            g_pick[what].now = i;
            picked(&n);
            return true;
        }
    return false;
}
int ed_tags_test_add(int what, const char *text) { return add_name(what, text); }

/* ================================================================ Project Settings > Tags & Layers */
static char g_was[2][LIST_MAX][NAME_CAP], g_new[2][NAME_CAP];

static void renamed(UiNode *n) {
    int what = (int)n->tag / 1000, i = (int)n->tag % 1000;
    char *name = name_of(what, i), *was = g_was[what][i];
    tidy_name(name);
    if (!strcmp(name, was)) return;
    bool twice = what == TAGS && !strcmp(name, "Untagged");
    for (int k = 0; k < slots(what); k++) twice |= k != i && name[0] && !strcmp(name_of(what, k), name);
    if (twice || (!name[0] && was[0])) {
        if (twice) ui_notify(ED.ui, "There's already a %s called %s", k_one[what], name);
        else ui_notify(ED.ui, "A %s needs a name. The bin beside it removes it", k_one[what]);
        lx_strcpy(name, NAME_CAP, was);
        ed_settings_rebuild();
        return;
    }
    int moved = 0;
    for (int k = 0; what == TAGS && was[0] && ED.scene && k < lx_scene_entity_count(ED.scene); k++) {   /* objects keep theirs */
        LxEntity e = lx_scene_entity_at(ED.scene, k);
        if (!strcmp(lx_entity_tag(ED.scene, e), was)) { lx_entity_set_tag(ED.scene, e, name); moved++; }
    }
    if (moved) { ed_mark_changed(); ed_commit(); }
    if (what == TAGS && was[0]) ui_notify(ED.ui, "Renamed here (%d object%s). Other scenes, graphs and scripts still say %s", moved, moved == 1 ? "" : "s", was);
    save_lists();
    ED.inspector_dirty = true;
    ed_settings_rebuild();
}
static void new_named(UiNode *n) {
    int what = (int)n->tag;
    if (!g_new[what][0]) return;
    if (find(what, g_new[what]) >= 0) ui_notify(ED.ui, "There's already a %s called %s", k_one[what], g_new[what]);
    else add_name(what, g_new[what]);
    g_new[what][0] = 0;
    ED.inspector_dirty = true;
    ed_settings_rebuild();
}
static void removed(UiNode *n) {
    int what = (int)n->tag / 1000, i = (int)n->tag % 1000, used = used_by(what, i);
    if (used) { ui_notify(ED.ui, "%d object%s in this scene use%s %s. Give %s another %s first", used, used == 1 ? "" : "s", used == 1 ? "s" : "", name_of(what, i), used == 1 ? "it" : "them", k_one[what]); return; }
    name_of(what, i)[0] = 0;
    save_lists();
    ED.inspector_dirty = true;
    ed_settings_rebuild();
}

static UiNode *list_row(UiNode *s, const char *number) {
    UiNode *row = ed_prop_row(s, number);
    row->first->w = 70;
    return row;
}
static void count_label(UiNode *row, int used) {
    char t[32] = "";
    if (used) snprintf(t, sizeof t, "%d object%s", used, used == 1 ? "" : "s");
    UiNode *l = ui_label(ED.ui, row, t);
    l->w = 80;
    l->font = UI_FONT_SMALL;
    l->fg = ui_theme(ED.ui)->text_dim;
    lx_strcpy(l->tooltip, sizeof l->tooltip, "In the scene that's open");
}
static void list(UiNode *body, int what) {
    static bool open[2] = {true, true};
    const UiTheme *th = ui_theme(ED.ui);
    UiNode *s = ed_section(body, UI_ICON_LIST, what == TAGS ? "Tags" : "Layers", &open[what], NULL);
    UiNode *h = ui_label(ED.ui, s, what == TAGS ? "What an object is. Scripts and graphs find things by their tag: the Player, every Enemy, the nearest Pickup."
                                                : "What an object collides with, and which raycasts find it. Which layers touch is set under Physics.");
    h->wrap = true;
    h->font = UI_FONT_SMALL;
    h->fg = th->text_dim;
    int n = 0;
    for (int i = -(what == TAGS); i < slots(what); i++) {
        bool fixed = i < 0;   /* Untagged, which every object starts as */
        int used = fixed ? 0 : used_by(what, i);
        if (!fixed && i > 0 && !name_of(what, i)[0] && !(what == LAYERS && used)) continue;
        if (!fixed && what == TAGS && !name_of(what, i)[0]) continue;
        char t[24];
        snprintf(t, sizeof t, "%s %d", k_One[what], what == TAGS ? n : i);
        n++;
        UiNode *row = list_row(s, t);
        static char untagged[NAME_CAP];
        lx_strcpy(untagged, sizeof untagged, "Untagged");
        if (!fixed) lx_strcpy(g_was[what][i], NAME_CAP, name_of(what, i));
        bool first = fixed || (what == LAYERS && i == 0);
        UiNode *f = ui_textfield(ED.ui, row, fixed ? untagged : name_of(what, i), NAME_CAP);
        f->grow = 1;
        f->h = 24;
        f->tag = fixed ? 0 : what * 1000 + i;
        f->on_change = fixed ? NULL : renamed;
        f->disabled = first;
        if (first) lx_strcpy(f->tooltip, sizeof f->tooltip, what == TAGS ? "What an object is until it's given a tag" : "The layer every object starts on");
        if (!first && !name_of(what, i)[0]) lx_strcpy(f->hint, sizeof f->hint, "used, but not named yet");
        count_label(row, used);
        UiNode *b = ui_icon_button(ED.ui, row, UI_ICON_TRASH, first ? "Always there" : "Remove", removed);
        b->w = b->h = 24;
        b->tag = fixed ? 0 : what * 1000 + i;
        b->disabled = first || (what == LAYERS && !name_of(what, i)[0]);
    }
    UiNode *row = list_row(s, "New");
    UiNode *f = ui_textfield(ED.ui, row, g_new[what], NAME_CAP);
    f->grow = 1;
    f->h = 24;
    f->tag = what;
    f->on_change = new_named;
    lx_strcpy(f->hint, sizeof f->hint, what == TAGS ? "Type a name and press Enter to add a tag" : "Type a name and press Enter to add a layer");
    count_label(row, 0);
    UiNode *b = ui_icon_button(ED.ui, row, UI_ICON_PLUS, what == TAGS ? "Add this tag" : "Add this layer", new_named);
    b->w = b->h = 24;
    b->tag = what;
}
void ed_tags_layers_page(UiNode *body) {
    ed_tags_learn();
    list(body, TAGS);
    list(body, LAYERS);
}
