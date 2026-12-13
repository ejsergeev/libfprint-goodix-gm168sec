// Offline SIGFM benchmark for the GM168SEC driver.
//
// Runs the UNMODIFIED native SIGFM pipeline (route-B preprocessing + the SIGFM
// SIFT matcher + the sigfm_engine gallery) on recorded raw frames, grouped into
// touches exactly as matchd/replay-test.py does, and prints per-session
// genuine/impostor accept counts so native SIGFM can be compared to the vendor
// engine ground truth (67/71 genuine, 0/69 impostor).
//
// Usage:
//   sigfm_bench <bg.bin> <session_dir> [<session_dir> ...]
// where each session_dir contains enroll/ genuine/ impostor/ of *-raw.bin files.
//
// Env knobs (all read by the matcher at runtime, so sweeps need no recompile):
//   TVERIFY   accept threshold on the sigfm score            (default 60)
//   SIGFM_DIST / SIGFM_LEN / SIGFM_ANG / SIGFM_MINMATCH      (matcher tolerances)
//   GAP_S     touch split gap in seconds                     (default 0.7)
//   ENROLL_CAP  max enroll touches kept                      (default 12)
//   LEARN     1 = adaptive-append rep of each genuine accept (default 0)
//   TADAPT    learn threshold when LEARN=1 (clamped >= TVERIFY, default 100)
//   ADAPT_MAX learned-template ring size when LEARN=1 (default 48, as the driver)
//   VERBOSE   1 = print every touch's score                  (default 0)

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <dirent.h>
#include <sys/stat.h>

extern "C" {
#include "goodix_gm168_pp.h"
}
#include "sigfm_engine.h"

static int    envi(const char* k, int d)    { const char* v = getenv(k); return v ? atoi(v) : d; }
static double envd(const char* k, double d)  { const char* v = getenv(k); return v ? atof(v) : d; }

static bool load_raw(const std::string& path, std::vector<uint16_t>& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.resize(GM168_PP_N);
    size_t n = fread(out.data(), 2, GM168_PP_N, f);
    fclose(f);
    return n == (size_t)GM168_PP_N;
}

struct Touch { std::vector<std::string> files; double t0; };

// List *-raw.bin in dir, sort by name, split into touches on mtime gap > gap_s.
static std::vector<Touch> touches(const std::string& dir, double gap_s) {
    std::vector<std::pair<double, std::string>> fs;
    DIR* d = opendir(dir.c_str());
    if (!d) return {};
    struct dirent* e;
    while ((e = readdir(d))) {
        std::string n = e->d_name;
        if (n.size() < 8 || n.substr(n.size() - 8) != "-raw.bin") continue;
        std::string p = dir + "/" + n;
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        double mt = (double)st.st_mtim.tv_sec + st.st_mtim.tv_nsec / 1e9;
        fs.push_back({mt, p});
    }
    closedir(d);
    // sort by filename (seq is zero-padded, continuous) for capture order
    std::sort(fs.begin(), fs.end(),
              [](auto& a, auto& b) { return a.second < b.second; });
    std::vector<Touch> ts;
    double prev = -1e18;
    for (auto& [mt, p] : fs) {
        if (ts.empty() || mt - prev > gap_s) ts.push_back(Touch{{}, mt});
        ts.back().files.push_back(p);
        prev = mt;
    }
    return ts;
}

static SigfmPress* make_press(const Touch& t, const std::vector<uint16_t>& bg) {
    SigfmPress* p = gm168_sigfm_press_new();
    std::vector<uint16_t> raw;
    std::vector<uint8_t> img8(GM168_PP_N);
    static int TRANSPOSE = envi("TRANSPOSE", 0);
    static std::vector<uint16_t> bgT;
    if (TRANSPOSE && bgT.empty()) {   // transpose bg once: 80w x 64h -> 64w x 80h
        bgT.resize(GM168_PP_N);
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 80; x++)
                bgT[x * 64 + y] = bg[y * 80 + x];
    }
    std::vector<uint16_t> rawT(GM168_PP_N);
    for (auto& f : t.files) {
        if (!load_raw(f, raw)) continue;
        const uint16_t* r = raw.data();
        const uint16_t* b = bg.data();
        if (TRANSPOSE) {
            for (int y = 0; y < 64; y++)
                for (int x = 0; x < 80; x++)
                    rawT[x * 64 + y] = raw[y * 80 + x];
            r = rawT.data(); b = bgT.data();
        }
        gm168_pp_route_b(r, b, img8.data());
        gm168_sigfm_press_add_frame(p, img8.data(), GM168_PP_W, GM168_PP_H);
    }
    return p;
}

struct Stat { std::vector<int> scores; int accepted = 0, total = 0; };

static void dump_stat(const char* label, const Stat& s) {
    std::vector<int> v = s.scores;
    std::sort(v.begin(), v.end());
    int mn = v.empty() ? 0 : v.front();
    int mx = v.empty() ? 0 : v.back();
    int md = v.empty() ? 0 : v[v.size() / 2];
    printf("  %-9s %3d/%-3d accepted   score[min/med/max]=%d/%d/%d\n",
           label, s.accepted, s.total, mn, md, mx);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s <bg.bin> <session_dir> [...]\n", argv[0]);
        return 2;
    }
    int    TVERIFY    = envi("TVERIFY", GM168_SIGFM_TVERIFY);
    double GAP_S      = envd("GAP_S", 0.7);
    int    ENROLL_CAP = envi("ENROLL_CAP", 12);
    int    LEARN      = envi("LEARN", 0);
    int    TADAPT     = std::max(envi("TADAPT", 100), TVERIFY);
    int    ADAPT_MAX  = std::max(envi("ADAPT_MAX", 48), 1);
    int    VERBOSE    = envi("VERBOSE", 0);

    std::vector<uint16_t> bg;
    if (!load_raw(argv[1], bg)) {
        fprintf(stderr, "cannot load bg %s (need %d u16)\n", argv[1], GM168_PP_N);
        return 2;
    }

    printf("TVERIFY=%d GAP_S=%.2f ENROLL_CAP=%d LEARN=%d DENSE=%d TRANSPOSE=%d  SIGFM_DIST=%.2f LEN=%.3f ANG=%.3f MINMATCH=%d\n",
           TVERIFY, GAP_S, ENROLL_CAP, LEARN, envi("DENSE",0), envi("TRANSPOSE",1),
           envd("SIGFM_DIST", 0.75), envd("SIGFM_LEN", 0.05),
           envd("SIGFM_ANG", 0.05), envi("SIGFM_MINMATCH", 5));

    Stat gtot, itot;
    for (int a = 2; a < argc; a++) {
        std::string sd = argv[a];
        auto et = touches(sd + "/enroll", GAP_S);
        auto gt = touches(sd + "/genuine", GAP_S);
        auto it = touches(sd + "/impostor", GAP_S);
        if ((int)et.size() > ENROLL_CAP) et.resize(ENROLL_CAP);

        // Build gallery. Default: one serialized press (its rep) per enroll
        // touch (what the driver stores). DENSE=1: every enroll frame becomes
        // its own single-frame press, maximising gallery coverage.
        int DENSE = envi("DENSE", 0);
        std::vector<SigfmPress*> eps;
        if (DENSE) {
            for (auto& t : et)
                for (auto& f : t.files) {
                    Touch one{{f}, t.t0};
                    eps.push_back(make_press(one, bg));
                }
        } else {
            for (auto& t : et) eps.push_back(make_press(t, bg));
        }
        uint8_t* blob = nullptr; size_t blen = 0;
        if (gm168_sigfm_serialize_presses(eps.data(), (int)eps.size(), &blob, &blen) != 0) {
            fprintf(stderr, "%s: enroll serialization failed\n", sd.c_str());
            for (auto* p : eps) gm168_sigfm_press_free(p);
            continue;
        }
        // Learned templates live in a fixed ring of ADAPT_MAX slots, as in the
        // driver: each one overwrites the slot under the write position.
        std::vector<std::vector<uint8_t>> ring(ADAPT_MAX);
        int next = 0;
        auto load_gallery = [&]() {
            SigfmGallery* gg = gm168_sigfm_gallery_load(blob, blen);
            for (auto& r : ring)
                if (gg && !r.empty())
                    gm168_sigfm_gallery_append_template(gg, r.data(), (int)r.size());
            return gg;
        };
        SigfmGallery* g = load_gallery();

        Stat gs, is;
        auto run = [&](std::vector<Touch>& ts, Stat& st, bool genuine) {
            for (auto& t : ts) {
                SigfmPress* p = make_press(t, bg);
                int score = gm168_sigfm_verify(g, p);
                if (score < 0) score = 0;
                int inl = gm168_sigfm_ransac_inliers(g, p);
                if (inl < 0) inl = 0;
                st.total++;
                st.scores.push_back(score);
                bool ok = score >= TVERIFY;
                if (ok) st.accepted++;
                if (VERBOSE)
                    printf("    %s %-10s score=%d inliers=%d%s\n", sd.c_str(),
                           genuine ? "genuine" : "impostor", score, inl,
                           ok ? "  ACCEPT" : "");
                if (genuine && LEARN && ok && score >= TADAPT) {
                    int rl = 0;
                    uint8_t* rep = gm168_sigfm_press_serialize_rep(p, &rl);
                    if (rep) {
                        ring[next].assign(rep, rep + rl);
                        next = (next + 1) % ADAPT_MAX;
                        free(rep);
                        gm168_sigfm_gallery_free(g);
                        g = load_gallery();
                    }
                }
                gm168_sigfm_press_free(p);
            }
        };
        run(gt, gs, true);
        run(it, is, false);

        printf("%s  (enroll touches=%d, gallery=%d)\n", sd.c_str(),
               (int)et.size(), gm168_sigfm_gallery_size(g));
        dump_stat("genuine", gs);
        dump_stat("impostor", is);

        gtot.accepted += gs.accepted; gtot.total += gs.total;
        for (int s : gs.scores) gtot.scores.push_back(s);
        itot.accepted += is.accepted; itot.total += is.total;
        for (int s : is.scores) itot.scores.push_back(s);

        gm168_sigfm_gallery_free(g);
        free(blob);
        for (auto* p : eps) gm168_sigfm_press_free(p);
    }

    printf("TOTAL\n");
    dump_stat("genuine", gtot);
    dump_stat("impostor", itot);
    return 0;
}
