#include "browse.h"
#include <algorithm>
#include <cmath>

std::string jstr(const std::string& s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 32) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o + "\"";
}

Browse::Browse(const Library& l) : lib_(l) { all_.id = ALL; all_.name = "All tracks"; }

void Browse::reset(std::shared_ptr<const Index> ix)
{
    ix_ = std::move(ix);
    all_.tracks = ix_ ? ix_->all() : std::vector<uint32_t>{};
    path_ = {{0, 0}}; list_ = nullptr;
    if (kids().size() > 1) path_[0].sel = 1;                // "All tracks" steht oben, vorgewählt ist wie immer die erste Playlist
    text_.clear(); view_.clear(); order_.clear();
    order_[ALL] = {Sort::TITLE, false};
    sel_ = top_ = 0; back_ = 0; fits_ = menu_ = bar_ = false; seq_++; rev_++;
}
void Browse::say(const std::string& t, const char* k, double now, double s) { msg_ = t; kind_ = k; msg_end_ = now + s; seq_++; }
void Browse::tick(double now) { if (msg_end_ && now > msg_end_) { msg_end_ = 0; msg_.clear(); seq_++; } }

std::vector<const Node*> Browse::kids() const
{
    auto v = lib_.children(path_.back().id);
    if (path_.size() == 1 && !all_.tracks.empty()) v.insert(v.begin(), &all_);
    return v;
}

// ---- die Liste ----
void Browse::make(uint32_t keep)
{
    rev_++; seq_++;
    view_.clear();
    if (!in_list()) return;
    if (text_.empty()) view_ = list_->tracks;
    else if (ix_) view_ = ix_->find(ix_->all(), text_);
    if (ix_) {
        if (fits_ && ref_.usable()) view_.erase(std::remove_if(view_.begin(), view_.end(), [&](uint32_t id) { return !ix_->fits(id, ref_); }), view_.end());
        const Order o = order_[list_id()];
        ix_->sort(view_, o.by, o.down);
    }
    const auto i = std::find(view_.begin(), view_.end(), keep);
    top_ = 0;
    select(i == view_.end() ? 0 : (int)(i - view_.begin()));
}
void Browse::select(int i)
{
    sel_ = clampv(i, 0, std::max(0, (int)view_.size() - 1));
    top_ = sel_ >= top_ + ROWS ? sel_ - ROWS + 1 : std::min(top_, sel_);
}
void Browse::find(const std::string& t, double now)
{
    if (!open(now) || !ix_ || t == text_) return;
    if (text_.empty()) back_ = list_ && !view_.empty() ? view_[sel_] : 0;
    text_ = t; menu_ = bar_ = false;
    until_ = now + stay(); used_ = now;
    make(text_.empty() ? back_ : 0);
}
void Browse::sort(Sort by, double now)
{
    if (!open(now) || !in_list()) return;
    Order& o = order_[list_id()];
    if (o.by == by) { if (by != Sort::ORDER || text_.empty()) o.down = !o.down; }
    else o = {by, by == Sort::DATE};                        // beim Datum die neuesten zuerst
    until_ = now + stay(); used_ = now; bar_ = false;
    make(0);
}
void Browse::fits(bool on, double now)
{
    if (!open(now) || !in_list()) return;
    until_ = now + stay(); used_ = now; bar_ = false; seq_++;
    now_ref_ = live_;
    if (on && !now_ref_.usable()) { say("Nothing is playing. Start a deck, then use Fits.", "info", now, 5); return; }
    fits_ = on; ref_ = now_ref_;
    make(view_.empty() ? 0 : view_[sel_]);
}
static bool other(const FitRef& a, const FitRef& b) { return a.deck != b.deck || a.key != b.key || fabs(a.bpm - b.bpm) > 0.25; }
void Browse::reference(const FitRef& r, double now)
{
    live_ = r;
    if (!other(r, now_ref_)) return;
    if (!open(now)) { now_ref_ = r; return; }
    if (now - used_ < 1.5) return;                          // nie umsortieren, während jemand gerade auswählt
    now_ref_ = r; used_ = now - 1;                          // am Tempofader höchstens alle halbe Sekunde
    if (fits_ && r.usable()) { ref_ = r; make(view_.empty() ? 0 : view_[sel_]); }
    seq_++;
}

// ---- Drehregler ----
int Browse::step(int v, double now)
{
    const double dt = now - spin_t_;
    spin_t_ = now;
    if (v * spin_ < 0) spin_ = 0;
    spin_ = spin_ * exp(-dt / 0.25) + v;
    const double rate = fabs(spin_) / 0.25, n = (double)view_.size();
    if (n < 100 || rate < 14) return v;
    return v * (int)std::min(1 + pow((rate - 14) / 7, 2), std::max(1.0, n / 60));
}
void Browse::jump(int dir)
{
    const int n = (int)view_.size(), one = dir < 0 ? -1 : 1;
    const Sort by = order_[list_id()].by;
    for (int k = abs(dir); k > 0 && n; k--) {
        if (by == Sort::ORDER || !ix_) { select(sel_ + one * std::max(10, n / 25)); continue; }
        const std::string here = ix_->group(view_[sel_], by);
        int i = sel_;
        if (one > 0) { while (i < n - 1 && ix_->group(view_[i], by) == here) i++; }
        else {                                              // erst an den Anfang der eigenen Gruppe, dann zur vorigen
            if (i > 0 && ix_->group(view_[i - 1], by) != here) i--;
            const std::string g = ix_->group(view_[i], by);
            while (i > 0 && ix_->group(view_[i - 1], by) == g) i--;
        }
        select(i);
    }
}
std::vector<int> Browse::bar_items() const
{
    std::vector<int> v{0};
    for (int s = 0; s < SORTS; s++) {
        if ((Sort)s == Sort::ORDER && text_.empty() && list_ == &all_) continue;
        if ((Sort)s == Sort::DATE && !(ix_ && ix_->dates())) continue;
        v.push_back(s + 1);
    }
    return v;
}
void Browse::bar_press(double now)
{
    const auto v = bar_items();
    const int k = v[clampv(bsel_, 0, (int)v.size() - 1)];
    if (k) sort((Sort)(k - 1), now); else fits(!fits_, now);
    bar_ = false;
}

void Browse::key(Key k, int v, double now)
{
    if (now < quiet_) return;
    if (!open(now)) {
        if (k == BACK || k == JUMP || k == BAR) return;
        seq_++;
        until_ = now + stay(); used_ = 0; bar_ = menu_ = false;
        w0_ = w1_ = k == TURN ? now : 0;
        if (fits_ && now_ref_.usable() && other(ref_, now_ref_)) { ref_ = now_ref_; make(view_.empty() ? 0 : view_[sel_]); }
        return;
    }
    seq_++;
    if (k == VIEW) { if (!text_.empty()) find("", now); until_ = 0; bar_ = menu_ = false; return; }
    if (k == TURN && now - w1_ < 0.25 && now - w0_ < 0.7) { w1_ = now; return; }       // Rest der Drehung, die nur öffnen sollte
    until_ = now + stay(); used_ = now; w1_ = 0;
    if (menu_) {
        if (k == TURN) msel_ = clampv(msel_ + v, 0, 1);
        else if (k == BACK) { menu_ = false; until_ = 0; }
        else if (k == PRESS) { menu_ = false; if (msel_ == 1) { until_ = 0; if (on_settings) on_settings(); } }
        return;
    }
    if (k == BAR) {
        if (!in_list()) return;
        bar_ = !bar_;
        const auto i = bar_items();
        bsel_ = (int)(std::find(i.begin(), i.end(), (int)order_[list_id()].by + 1) - i.begin());
        return;
    }
    if (bar_) {                                             // solange die Leiste dran ist, lädt keine Taste
        if (k == TURN || k == JUMP) bsel_ = clampv(bsel_ + v, 0, (int)bar_items().size() - 1);
        else if (k == BACK) bar_ = false;
        else bar_press(now);
        return;
    }
    if (k == TURN || k == JUMP) {
        if (!in_list()) path_.back().sel = clampv(path_.back().sel + v, 0, std::max(0, (int)kids().size() - 1));
        else if (k == JUMP) jump(v);
        else select(sel_ + step(v, now));
    } else if (k == BACK) {
        if (!text_.empty()) find("", now);
        else if (list_) { list_ = nullptr; make(0); }
        else if (path_.size() > 1) path_.pop_back();
        else { menu_ = true; msel_ = 0; }
    } else if (in_list()) {
        if (!view_.empty()) load(view_[sel_], v, now);
    } else {
        auto c = kids();
        if (c.empty()) return;
        const Node* n = c[std::min<size_t>(path_.back().sel, c.size() - 1)];
        if (n->folder) path_.push_back({n->id, 0});
        else { list_ = n; sel_ = top_ = 0; make(0); }
    }
}

void Browse::tap(int no, uint32_t id, double now)
{
    if (now < quiet_ || !open(now) || no < 0) return;
    if (menu_) msel_ = std::min(no, 1);
    else if (in_list()) {
        if (no >= (int)view_.size() || (id && view_[no] != id)) return;     // inzwischen eine andere Liste
        sel_ = no;
        if (sel_ < top_ || sel_ >= top_ + ROWS) top_ = std::max(0, sel_ - ROWS / 2);
    } else if (no < (int)kids().size()) path_.back().sel = no;
    until_ = now + stay(); used_ = now; w0_ = w1_ = 0; bar_ = false;
    seq_++;
}
void Browse::load(uint32_t id, int deck, double now)
{
    if (now < quiet_ || !open(now) || menu_ || !in_list()) return;
    auto i = std::find(view_.begin(), view_.end(), id);
    if (i == view_.end()) return;
    if (view_[sel_] != id) sel_ = (int)(i - view_.begin());
    if (on_load) on_load(deck, id);
    if (!text_.empty()) find("", now);                      // danach steht wieder die Liste da, in der man vorher war
    quiet_ = now + 0.6; until_ = 0; msg_.clear(); bar_ = false; seq_++;
}

// ---- für die Oberfläche ----
static std::string num(double x) { char b[32]; snprintf(b, sizeof b, "%.1f", x); return b; }

std::string Browse::row(uint32_t id, int no, const std::set<uint32_t>& on) const
{
    const TrackInfo* t = lib_.track(id);
    if (!t) return "{}";
    const std::string bad = broken ? broken(*t) : "", g = ix_ && in_list() ? ix_->group(id, order_.count(list_id()) ? order_.at(list_id()).by : Sort::ORDER) : "";
    return "{\"id\":" + std::to_string(id) + ",\"title\":" + jstr(t->title) + ",\"artist\":" + jstr(t->artist) + ",\"bpm\":" + num(t->bpm) +
           ",\"key\":" + jstr(t->key) + ",\"dur\":" + std::to_string(t->dur) + ",\"date\":" + jstr(t->added) + ",\"loaded\":" + (on.count(id) ? "true" : "false") +
           (played && played(*t) ? ",\"played\":true" : "") + (bad.empty() ? "" : ",\"bad\":" + jstr(bad)) + (g.empty() ? "" : ",\"g\":" + jstr(g)) + ",\"no\":" + std::to_string(no) + "}";
}
std::string Browse::rows(const std::vector<uint32_t>& v, int top, int n, const std::set<uint32_t>& on) const
{
    std::string r = "[";
    for (int i = std::max(0, top); i < (int)v.size() && i < top + n; i++) r += (r.size() > 1 ? "," : "") + row(v[i], i + 1, on);
    return r + "]";
}
std::string Browse::rows_json(int from, int n, const std::set<uint32_t>& on) const
{
    from = std::max(0, from);
    return "{\"rev\":" + std::to_string(rev_) + ",\"from\":" + std::to_string(from) + ",\"rows\":" + (in_list() ? rows(view_, from, clampv(n, 1, 60), on) : "[]") + "}";
}

std::string Browse::json(const std::set<uint32_t>& on) const
{
    std::string msg = msg_.empty() ? "null" : "{\"text\":" + jstr(msg_) + ",\"kind\":" + jstr(kind_) + "}";
    std::string o = "{\"lib\":true,\"msg\":" + msg + ",\"rev\":" + std::to_string(rev_) + ",\"q\":" + jstr(text_) + ",\"dates\":" + (ix_ && ix_->dates() ? "true" : "false");
    if (menu_)
        return o + ",\"focus\":\"tree\",\"title\":\"SOURCE\",\"count\":null,\"sel\":null,\"tree\":[{\"name\":\"USB1\",\"level\":0,\"pl\":false,\"n\":\"\"},"
                   "{\"name\":\"Settings\",\"level\":0,\"pl\":false,\"n\":\"\"}],\"tree_sel\":" + std::to_string(msel_) + ",\"rows\":[]}";
    if (in_list()) {
        const auto s = order_.find(list_id());
        const Order by = s == order_.end() ? Order{} : s->second;
        const FitRef& f = fits_ ? ref_ : now_ref_;
        const auto items = bar_items();
        std::string bar = "null";
        if (bar_) { const int k = items[clampv(bsel_, 0, (int)items.size() - 1)]; bar = k ? jstr(sort_name((Sort)(k - 1))) : "\"fits\""; }
        return o + ",\"focus\":\"list\",\"title\":" + jstr(text_.empty() ? list_->name : "Search") + ",\"all\":" + (text_.empty() && list_ == &all_ ? "true" : "false") + ",\"count\":" + std::to_string(view_.size()) +
               ",\"of\":" + std::to_string(text_.empty() ? list_->tracks.size() : all_.tracks.size()) + ",\"sort\":" + jstr(sort_name(by.by)) + ",\"down\":" + (by.down ? "true" : "false") + ",\"bar\":" + bar +
               ",\"fits\":{\"on\":" + (fits_ ? "true" : "false") + ",\"deck\":" + std::to_string(f.usable() ? f.deck : 0) + ",\"key\":" + jstr(camelot_name(f.key)) + ",\"lo\":" + num(f.lo()) + ",\"hi\":" + num(f.hi()) + "}" +
               ",\"sel\":" + (view_.empty() ? "null" : std::to_string(sel_ - top_)) + ",\"rows\":" + rows(view_, top_, ROWS, on) + "}";
    }
    auto c = kids();
    int s = path_.back().sel;
    const Node* cur = lib_.node(path_.back().id);
    o += ",\"focus\":\"tree\",\"title\":" + jstr(cur ? cur->name : "PLAYLIST") + ",\"count\":null,\"sel\":null,\"tree\":[";
    for (size_t i = 0; i < c.size(); i++)
        o += (i ? "," : "") + std::string("{\"name\":") + jstr(c[i]->name) + ",\"level\":0,\"pl\":" + (c[i]->folder ? "false" : "true") + (c[i] == &all_ ? ",\"all\":true" : "") + ",\"n\":" + std::to_string(c[i]->tracks.size()) + "}";
    return o + "],\"tree_sel\":" + (c.empty() ? "null" : std::to_string(s)) + ",\"rows\":" + (s < (int)c.size() ? rows(c[s]->tracks, 0, ROWS, on) : "[]") + "}";
}
