// Übersetzt VU1-Mikroprogramme aus einer ELF nach C++ (Laufzeitseite: runtime/ps2_vu1_static.h).
//
//   vu1_recomp <td3.elf> <ausgabe.cpp>
//
// Programme werden an ihrem VIF-MPG-Kopf mit Ladeadresse 0 erkannt. Der Ablauf wird mit vollem Pipeline-
// Zustand (Restlatenzen von VF/VI/Q/P, schwebende MAC-/Clip-Flags) durchgerechnet. Jeder Block entsteht
// einmal je Zustand, mit dem er erreicht wird; damit stehen Wartetakte und der Zeitpunkt, zu dem Q, P und
// Flags sichtbar werden, schon bei der Übersetzung fest. Nur die Dauer eines XGKICK hängt von den Daten ab.
//
// Dekodiert wird mit dem Dekoder der Laufzeit (VU1Translator ist dort als friend eingetragen).
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include "lib/vu/ps2_vu1_fast.cpp"

using std::format;
using std::string;
using std::vector;

// Der Dekoder zieht die Ausführung mit, beim Übersetzen läuft sie nie.
void PS2Memory::submitGifPacket(GifPathId, const uint8_t *, uint32_t, bool, bool) {}
void GS::processGIFPacket(const uint8_t *, uint32_t) {}

enum BranchKind : uint8_t
{
    NoBranch,
    Always,
    Conditional, // Bedingung in cond
    Indirect     // Ziel in jumpTo
};

struct State
{
    uint16_t pc = 0; // Paarindex
    std::array<std::array<uint8_t, 4>, 32> vf{};
    std::array<uint8_t, 17> vi{};
    uint8_t q = 0;
    uint8_t efuFree = 0;
    vector<uint8_t> p, mac, clip; // schwebende Ergebnisse, das älteste zuerst
    uint8_t backup = 0;
    bool kickReady = false, ending = false;
    BranchKind branch = NoBranch;
    uint16_t target = 0;
    uint16_t branchPc = 0; // nur für Indirect
    auto operator<=>(const State &) const = default;
};

using Clean = std::array<uint8_t, 33>; // Lanes, die sicher weder Inf noch NaN sind (Bit 3 = x)

struct Version
{
    State state;
    Clean clean{};
};

struct VU1Translator
{
    using Core = VU1Interpreter::FastCore;
    using Pair = Core::Pair;

    vector<Pair> code;
    std::set<uint16_t> entries, leaders;
    std::map<uint16_t, vector<uint16_t>> returns; // JR -> mögliche Rücksprungstellen
    std::map<State, int> ids;
    std::deque<Version> versions;
    bool changed = false;

    // ---- Eigenschaften eines Paars ------------------------------------------------------------
    static uint32_t upperWord(const Pair &d) { return static_cast<uint32_t>(d.raw >> 32); }
    static uint32_t lowerOp(const Pair &d) { return d.lowerWord >> 25; }
    static bool isLower(const Pair &d) { return d.order != Core::Immediate; }
    static bool isBranch(const Pair &d) { return isLower(d) && lowerOp(d) >= 0x20u && lowerOp(d) <= 0x2Fu; }
    static bool readsMac(const Pair &d) { return isLower(d) && lowerOp(d) >= 0x18u && lowerOp(d) <= 0x1Bu; }
    static bool readsClip(const Pair &d)
    {
        const uint32_t op = lowerOp(d);
        return isLower(d) && (op == 0x10u || op == 0x12u || op == 0x13u || op == 0x1Cu);
    }
    static bool usesEfu(const Pair &d) { return (d.special & (Core::SpecialEfu | Core::SpecialWaitP)) != 0u; }
    struct Upper
    {
        enum Kind
        {
            Nop,
            Arith,
            Itof,
            Ftoi,
            Abs,
            Clip
        } kind = Nop;
        int op = 0, src = 0; // wie Core::Op und Core::Src
        bool acc = false;
        int shift = 0;
    };
    static Upper upperOf(const Pair &d)
    {
        const uint32_t w = upperWord(d);
        uint32_t op = w & 0x3Fu;
        Upper u;
        u.kind = Upper::Arith;
        u.acc = op >= 0x3Cu;
        if (u.acc)
        {
            op = (w & 3u) | ((w >> 4) & 0x7Cu);
            static constexpr int shifts[4] = {0, 4, 12, 15};
            if (op >= 0x10u && op <= 0x17u)
                return {op < 0x14u ? Upper::Itof : Upper::Ftoi, 0, 0, false, shifts[op & 3u]};
            if (op == 0x1Du)
                return {Upper::Abs};
            if (op == 0x1Fu)
                return {Upper::Clip};
            if (op == 0x2Fu || op == 0x30u)
                return {};
        }
        u.src = static_cast<int>(op & 3u);
        if (op < 0x1Cu)
        {
            static constexpr int ops[7] = {Core::Add, Core::Sub, Core::Madd, Core::Msub, Core::Max, Core::Min, Core::Mul};
            u.op = ops[op >> 2];
            return u;
        }
        const auto set = [&u](int operation, int source)
        {
            u.op = operation;
            u.src = source;
        };
        switch (op)
        {
        case 0x1C: set(Core::Mul, Core::SrcQ); break;
        case 0x1D: set(Core::Max, Core::SrcI); break;
        case 0x1E: set(Core::Mul, Core::SrcI); break;
        case 0x1F: set(Core::Min, Core::SrcI); break;
        case 0x20: set(Core::Add, Core::SrcQ); break;
        case 0x21: set(Core::Madd, Core::SrcQ); break;
        case 0x22: set(Core::Add, Core::SrcI); break;
        case 0x23: set(Core::Madd, Core::SrcI); break;
        case 0x24: set(Core::Sub, Core::SrcQ); break;
        case 0x25: set(Core::Msub, Core::SrcQ); break;
        case 0x26: set(Core::Sub, Core::SrcI); break;
        case 0x27: set(Core::Msub, Core::SrcI); break;
        case 0x28: set(Core::Add, Core::SrcVt); break;
        case 0x29: set(Core::Madd, Core::SrcVt); break;
        case 0x2A: set(Core::Mul, Core::SrcVt); break;
        case 0x2B: set(Core::Max, Core::SrcVt); break;
        case 0x2C: set(Core::Sub, Core::SrcVt); break;
        case 0x2D: set(Core::Msub, Core::SrcVt); break;
        case 0x2E: set(Core::Cross, Core::SrcVt); break;
        case 0x2F: set(Core::Min, Core::SrcVt); break;
        default: break;
        }
        return u;
    }
    static bool readsQ(const Pair &d)
    {
        const Upper u = upperOf(d);
        return (u.kind == Upper::Arith && u.src == Core::SrcQ) || (d.special & Core::SpecialFdiv) != 0u;
    }
    static uint8_t efuLatency(const Pair &d) // wie queueP in ps2_vu1_lower.cpp
    {
        switch ((d.lowerWord & 3u) | ((d.lowerWord >> 4) & 0x7Cu))
        {
        case 0x70: return 11;
        case 0x71:
        case 0x72:
        case 0x77: return 18;
        case 0x73: return 24;
        case 0x74:
        case 0x75:
        case 0x7C: return 54;
        case 0x76:
        case 0x78:
        case 0x7A: return 12;
        case 0x79: return 29;
        case 0x7D: return 44;
        default: return 0;
        }
    }
    uint16_t branchTarget(uint16_t pc) const { return static_cast<uint16_t>((pc + 1 + code[pc].imm) & (Core::kPairs - 1)); }
    // Was diese Übersetzung nicht abbildet, übernimmt der Interpreter.
    bool unsupported(const State &s) const
    {
        if (s.pc >= code.size())
            return true;
        const Pair &d = code[s.pc];
        if (d.reserved || (s.branch != NoBranch && (isBranch(d) || s.ending)) || (s.ending && d.eBit))
            return true;
        if (isLower(d) && lowerOp(d) >= 0x14u && lowerOp(d) <= 0x17u) // Status-Flags werden nicht nachgeführt
            return true;
        return isLower(d) && d.lower == Core::efu && efuLatency(d) == 0u;
    }

    // ---- Kontrollfluss ------------------------------------------------------------------------
    struct Point
    {
        uint16_t pc;
        BranchKind branch;
        uint16_t target, branchPc;
        bool ending;
        auto operator<=>(const Point &) const = default;
    };
    static BranchKind branchKind(const Pair &d)
    {
        if (!isBranch(d))
            return NoBranch;
        const uint32_t op = lowerOp(d);
        return op <= 0x21u ? Always : op <= 0x25u ? Indirect : Conditional;
    }
    vector<Point> successors(const Point &at) const
    {
        if (at.pc >= code.size() || at.ending)
            return {};
        const Pair &d = code[at.pc];
        const uint16_t next = static_cast<uint16_t>(at.pc + 1);
        const auto go = [&](uint16_t pc)
        { return Point{pc, NoBranch, 0, 0, d.eBit}; };
        switch (at.branch)
        {
        case Always: return {go(at.target)};
        case Conditional: return {go(at.target), go(next)};
        case Indirect:
        {
            vector<Point> r;
            if (const auto it = returns.find(at.branchPc); it != returns.end())
                for (uint16_t pc : it->second)
                    r.push_back(go(pc));
            return r;
        }
        default: break;
        }
        Point p = go(next);
        p.branch = branchKind(d);
        if (p.branch == Always || p.branch == Conditional)
            p.target = branchTarget(at.pc);
        if (p.branch == Indirect)
            p.branchPc = at.pc;
        return {p};
    }
    // Läuft ab einem BAL-Ziel bis zu den JR dieser Funktion; innere BAL kehren hinter sich zurück.
    void collectReturns()
    {
        for (uint16_t call = 0; call < code.size(); ++call)
        {
            if (!isBranch(code[call]) || lowerOp(code[call]) != 0x21u)
                continue;
            const uint16_t back = static_cast<uint16_t>(call + 2);
            std::set<uint16_t> seen;
            vector<uint16_t> work{branchTarget(call)};
            while (!work.empty())
            {
                const uint16_t pc = work.back();
                work.pop_back();
                if (pc >= code.size() || !seen.insert(pc).second)
                    continue;
                const Pair &d = code[pc];
                if (d.eBit)
                    continue;
                const BranchKind kind = branchKind(d);
                if (kind == NoBranch)
                    work.push_back(static_cast<uint16_t>(pc + 1));
                if (kind == Conditional || (kind == Always && lowerOp(d) != 0x21u))
                    work.push_back(branchTarget(pc));
                if (kind == Conditional || (kind == Always && lowerOp(d) == 0x21u))
                    work.push_back(static_cast<uint16_t>(pc + 2));
                if (kind == Indirect)
                    if (auto &list = returns[pc]; std::find(list.begin(), list.end(), back) == list.end())
                        list.push_back(back);
            }
        }
    }
    void findEntries()
    {
        std::set<uint16_t> reached;
        const auto walk = [&](uint16_t start)
        {
            entries.insert(start);
            std::set<Point> seen;
            vector<Point> work{{start, NoBranch, 0, 0, false}};
            while (!work.empty())
            {
                const Point p = work.back();
                work.pop_back();
                if (p.pc >= code.size() || !seen.insert(p).second)
                    continue;
                reached.insert(p.pc);
                for (const Point &n : successors(p))
                    work.push_back(n);
            }
        };
        // Am Anfang steht eine Sprungtabelle mit einem Eintrag alle 32 Bytes. Nach jedem Programmende kann
        // MSCNT weitermachen. Weitere MSCAL-Ziele stehen hinter einem unbedingten Sprung; was danach noch
        // niemand erreicht, ist ebenfalls eines.
        walk(0);
        for (uint16_t pc = 4; pc < code.size() && (code[pc].lower == Core::nop || branchKind(code[pc]) == Always); pc += 4)
            if (branchKind(code[pc]) == Always)
                walk(pc);
        for (uint16_t pc = 2; pc < code.size(); ++pc)
        {
            const Pair &before = code[pc - 2u];
            if (before.eBit || (branchKind(before) == Always && lowerOp(before) == 0x20u) || branchKind(before) == Indirect)
                walk(pc);
        }
        for (uint16_t pc = 0; pc < code.size(); ++pc)
            if (!reached.contains(pc) && code[pc].raw != 0u)
                walk(pc);

        leaders = entries;
        for (uint16_t pc = 0; pc < code.size(); ++pc)
        {
            const BranchKind kind = branchKind(code[pc]);
            if (kind == Always || kind == Conditional)
                leaders.insert(branchTarget(pc));
            if (kind != NoBranch)
                leaders.insert(static_cast<uint16_t>(pc + 2));
        }
    }

    // ---- Zustand ------------------------------------------------------------------------------
    template <typename F>
    static void eachLatency(State &s, F &&f)
    {
        for (auto &reg : s.vf)
            for (uint8_t &v : reg)
                f(v);
        for (uint8_t &v : s.vi)
            f(v);
        f(s.q);
        f(s.efuFree);
        for (auto *list : {&s.p, &s.mac, &s.clip})
            for (uint8_t &v : *list)
                f(v);
    }
    static State aged(State s, uint32_t by)
    {
        eachLatency(s, [by](uint8_t &v)
                    { v = static_cast<uint8_t>(v > by ? v - by : 0u); });
        return s;
    }
    static uint32_t longest(State s)
    {
        uint32_t most = 0;
        eachLatency(s, [&most](uint8_t &v)
                    { most = std::max<uint32_t>(most, v); });
        return most;
    }
    uint32_t waitCycles(const State &s) const
    {
        const Pair &d = code[s.pc];
        uint32_t w = 0;
        for (uint32_t n = 0; n < d.readCount; ++n)
            for (uint32_t c = 0; c < 4u; ++c)
                if ((d.readLanes[n] & (8u >> c)) != 0u)
                    w = std::max<uint32_t>(w, s.vf[d.readReg[n]][c]);
        w = std::max<uint32_t>(w, std::max(s.vi[d.viRead0], s.vi[d.viRead1]));
        if ((d.special & Core::SpecialFdiv) != 0u)
            w = std::max<uint32_t>(w, s.q);
        if ((d.special & Core::SpecialEfu) != 0u)
            w = std::max<uint32_t>(w, s.efuFree);
        if ((d.special & Core::SpecialWaitP) != 0u)
            for (uint8_t v : s.p)
                w = std::max<uint32_t>(w, v);
        return w;
    }
    // Vergisst alles, was kein erreichbares Paar mehr beobachten kann: Ein Paar dauert mindestens einen Takt.
    void simplify(State &s) const
    {
        State keep;
        bool q = false, efu = false;
        uint32_t macReader = ~0u, clipReader = ~0u, pReader = ~0u;
        std::set<Point> frontier{{s.pc, s.branch, s.target, s.branchPc, s.ending}};
        const uint32_t depth = longest(s);
        for (uint32_t k = 0; k < depth && !frontier.empty(); ++k)
        {
            std::set<Point> next;
            for (const Point &at : frontier)
            {
                if (at.pc >= code.size())
                    continue;
                const Pair &d = code[at.pc];
                for (uint32_t n = 0; n < d.readCount; ++n)
                    for (uint32_t c = 0; c < 4u; ++c)
                        if ((d.readLanes[n] & (8u >> c)) != 0u && s.vf[d.readReg[n]][c] > k)
                            keep.vf[d.readReg[n]][c] = s.vf[d.readReg[n]][c];
                for (uint8_t reg : {d.viRead0, d.viRead1})
                    if (s.vi[reg] > k)
                        keep.vi[reg] = s.vi[reg];
                q |= readsQ(d) && s.q > k;
                efu |= usesEfu(d);
                if (readsMac(d))
                    macReader = std::min(macReader, k);
                if (readsClip(d))
                    clipReader = std::min(clipReader, k);
                if (usesEfu(d) || (isLower(d) && d.lower == Core::mfp))
                    pReader = std::min(pReader, k);
                for (const Point &n : successors(at))
                    next.insert(n);
            }
            frontier = std::move(next);
        }
        s.vf = keep.vf;
        s.vi = keep.vi;
        if (!q)
            s.q = 0;
        if (!efu)
            s.efuFree = 0;
        // Ein Ergebnis, das bis zu seinem Termin niemand liest, kann sofort gelten.
        const auto land = [](vector<uint8_t> &list, uint32_t reader)
        {
            for (uint8_t &v : list)
                if (reader >= v)
                    v = 0;
        };
        land(s.mac, macReader);
        land(s.clip, clipReader);
        land(s.p, pReader);
        if (s.pc >= code.size() || !isBranch(code[s.pc]) || (code[s.pc].viRead0 != s.backup && code[s.pc].viRead1 != s.backup))
            s.backup = 0;
    }

    int versionFor(const State &s, const Clean &clean)
    {
        const auto [it, fresh] = ids.emplace(s, static_cast<int>(versions.size()));
        if (fresh)
        {
            versions.push_back({s, clean});
            changed = true;
            return it->second;
        }
        Version &v = versions[it->second];
        for (uint32_t r = 0; r < clean.size(); ++r)
            if ((v.clean[r] & ~clean[r]) != 0)
            {
                v.clean[r] &= clean[r];
                changed = true;
            }
        return it->second;
    }

    // ---- Ausgabe eines Blocks -----------------------------------------------------------------
    // Welcher C++-Name gerade den Wert eines Registers trägt
    struct Values
    {
        std::array<string, 33> vf, vfClean; // vfClean: bereits bereinigte Fassung im Block
        std::array<string, 17> vi;
        string acc = "acc", q = "q", qNext = "qNext", p = "p", i = "immediate", r = "random";
        string mac = "mac", clip = "clip", workingClip = "workingClip", backup = "backup", cond = "cond", jumpTo = "jumpTo";
        vector<string> pNext, macNext, clipNext;
    };
    static Values homeValues(const State &s)
    {
        Values v;
        v.vf[0] = "v0";
        v.vi[0] = "0";
        for (uint32_t r = 1; r < 32u; ++r)
            v.vf[r] = format("v{}", r);
        for (uint32_t r = 1; r < 16u; ++r)
            v.vi[r] = format("i{}", r);
        if (s.q == 0u)
            v.qNext = v.q;
        for (size_t k = 0; k < s.p.size(); ++k)
            v.pNext.push_back(format("pNext{}", k));
        for (size_t k = 0; k < s.mac.size(); ++k)
            v.macNext.push_back(format("macNext{}", k));
        for (size_t k = 0; k < s.clip.size(); ++k)
            v.clipNext.push_back(format("clipNext{}", k));
        return v;
    }

    struct Block
    {
        VU1Translator &t;
        State s;
        Clean clean;
        Values v;
        string text;
        int temps = 0, pendingCycles = 0;

        void statement(const string &line) { text += "        " + line + "\n"; }
        string temp(const char *type, const string &value)
        {
            const string name = format("t{}", temps++);
            statement(format("const {} {} = {};", type, name, value));
            return name;
        }
        void wait(uint32_t cycles)
        {
            pendingCycles += static_cast<int>(cycles);
            s = aged(s, cycles);
            land();
        }
        void land()
        {
            if (s.q == 0u)
                v.q = v.qNext;
            const auto commit = [](vector<uint8_t> &times, vector<string> &names, string &value)
            {
                size_t n = 0;
                while (n < times.size() && times[n] == 0u)
                    value = names[n++];
                times.erase(times.begin(), times.begin() + static_cast<ptrdiff_t>(n));
                names.erase(names.begin(), names.begin() + static_cast<ptrdiff_t>(n));
            };
            commit(s.p, v.pNext, v.p);
            commit(s.mac, v.macNext, v.mac);
            commit(s.clip, v.clipNext, v.clip);
        }
        void flushCycles()
        {
            if (pendingCycles != 0)
                statement(format("cycle += {};", pendingCycles));
            pendingCycles = 0;
        }
        // Ein Operand, bei dem die benutzten Lanes weder Inf noch NaN enthalten
        string source(uint8_t reg, uint32_t lanes)
        {
            if ((clean[reg] & lanes) == lanes)
                return v.vf[reg];
            if (v.vfClean[reg].empty())
                v.vfClean[reg] = temp("__m128", format("operand({})", v.vf[reg]));
            return v.vfClean[reg];
        }
        static int blend(uint32_t dest) { return static_cast<int>(((dest & 8u) >> 3) | ((dest & 4u) >> 1) | ((dest & 2u) << 1) | ((dest & 1u) << 3)); }
        void setVf(uint8_t reg, const string &value, uint32_t dest, uint32_t cleanLanes)
        {
            if (value.empty() || reg == 0u || reg >= 32u || dest == 0u)
                return;
            v.vf[reg] = dest == 15u ? value : temp("__m128", format("_mm_blend_ps({}, {}, {})", v.vf[reg], value, blend(dest)));
            v.vfClean[reg].clear();
            clean[reg] = static_cast<uint8_t>((clean[reg] & ~dest) | (cleanLanes & dest));
        }

        // Überträgt die Werte des Blocks in die festen Variablen.
        string transfer() const
        {
            const Values home = homeValues(s);
            string first, second;
            int n = 0;
            const auto move = [&](const char *type, const string &to, const string &from)
            {
                if (to == from)
                    return;
                first += format(" const {} m{} = {};", type, n, from);
                second += format(" {} = m{};", to, n++);
            };
            for (uint32_t r = 1; r < 32u; ++r)
                move("__m128", home.vf[r], v.vf[r]);
            for (uint32_t r = 1; r < 16u; ++r)
                move("int32_t", home.vi[r], v.vi[r]);
            move("__m128", home.acc, v.acc);
            move("float", home.q, v.q);
            if (s.q != 0u)
                move("float", home.qNext, v.qNext);
            move("float", home.p, v.p);
            move("float", home.i, v.i);
            move("uint32_t", home.r, v.r);
            move("uint32_t", home.mac, v.mac);
            move("uint32_t", home.clip, v.clip);
            move("uint32_t", home.workingClip, v.workingClip);
            if (s.backup != 0u)
                move("int32_t", home.backup, v.backup);
            if (s.branch == Conditional)
                move("bool", home.cond, v.cond);
            if (s.branch == Indirect)
                move("uint32_t", home.jumpTo, v.jumpTo);
            for (size_t k = 0; k < v.pNext.size(); ++k)
                move("float", home.pNext[k], v.pNext[k]);
            for (size_t k = 0; k < v.macNext.size(); ++k)
                move("uint32_t", home.macNext[k], v.macNext[k]);
            for (size_t k = 0; k < v.clipNext.size(); ++k)
                move("uint32_t", home.clipNext[k], v.clipNext[k]);
            return first + second;
        }
        string jump(uint16_t from) const
        {
            Block b = *this;
            b.text.clear();
            t.simplify(b.s);
            b.land();
            const int id = t.versionFor(b.s, b.clean);
            string line = b.transfer();
            if (b.s.pc <= from && !b.s.kickReady) // eine Endlosschleife darf das Spiel nicht aufhalten
                line += format(" if (cycle > kMaxCycles) {{ exitPc = {}; goto leave; }}", b.s.pc * 8);
            return format("{{{} goto L{}; }}", line, id);
        }
        string leave(const string &pc, bool done) const
        {
            Block b = *this;
            b.s = aged(b.s, 255);
            b.land();
            b.s.backup = 0;
            b.s.branch = NoBranch;
            return format("{{{} exitPc = {}; {}goto leave; }}", b.transfer(), pc, done ? "" : "result = VU1StaticResult::Interpret; ");
        }
    };

    struct Result
    {
        string vf;
        uint32_t clean = 0;
    };
    // Oberer Befehl: liest alles aus dem Zustand vor dem Paar, eingetragen wird später.
    static Result upper(Block &b, const Pair &d, string &macValue, string &clipValue, string &accValue)
    {
        const Upper u = upperOf(d);
        const uint32_t dest = d.uDest;
        switch (u.kind)
        {
        case Upper::Nop: return {};
        case Upper::Abs: return {b.temp("__m128", format("absolute({})", b.source(d.ufs, dest))), 15u};
        case Upper::Itof: return {b.temp("__m128", format("toFloat({}, {:.10e}f)", b.v.vf[d.ufs], 1.0 / (1 << u.shift))), 15u};
        case Upper::Ftoi: return {b.temp("__m128", format("toInt({}, {}.0f)", b.source(d.ufs, dest), 1 << u.shift)), 0u};
        case Upper::Clip:
            clipValue = b.temp("uint32_t", format("clipFlags({}, {}, {})", b.v.workingClip, b.v.vf[d.ufs], b.v.vf[d.uft]));
            return {};
        case Upper::Arith: break;
        }
        const bool cross = u.op == Core::Cross;
        const string x = b.source(d.ufs, cross ? 14u : dest);
        string y;
        if (u.src == Core::SrcQ)
            y = format("_mm_set1_ps({})", b.v.q);
        else if (u.src == Core::SrcI)
            y = format("_mm_set1_ps({})", b.v.i);
        else if (u.src == Core::SrcVt)
            y = b.source(d.uft, cross ? 14u : dest);
        else
            y = format("_mm_permute_ps({}, {:#x})", b.source(d.uft, 8u >> u.src), u.src * 0x55);
        string value;
        switch (u.op)
        {
        case Core::Max: return {b.temp("__m128", format("_mm_max_ps({}, {})", x, y)), 15u};
        case Core::Min: return {b.temp("__m128", format("_mm_min_ps({}, {})", x, y)), 15u};
        case Core::Add: value = format("_mm_add_ps({}, {})", x, y); break;
        case Core::Sub: value = format("_mm_sub_ps({}, {})", x, y); break;
        case Core::Mul: value = format("_mm_mul_ps({}, {})", x, y); break;
        case Core::Madd: value = format("_mm_add_ps({}, _mm_mul_ps({}, {}))", b.v.acc, x, y); break;
        case Core::Msub: value = format("_mm_sub_ps({}, _mm_mul_ps({}, {}))", b.v.acc, x, y); break;
        default:
            value = u.acc ? format("crossProduct({}, {})", x, y) : format("_mm_sub_ps({}, crossProduct({}, {}))", b.v.acc, x, y);
            value = format("_mm_blend_ps({}, _mm_setzero_ps(), 8)", value);
            break;
        }
        value = b.temp("__m128", value);
        if (dest != 0u)
            macValue = b.temp("uint32_t", format("macFlags({}, {}u)", value, dest));
        if (!u.acc)
            return {value, 15u};
        if (dest != 0u)
            accValue = dest == 15u ? value : b.temp("__m128", format("_mm_blend_ps({}, {}, {})", b.v.acc, value, Block::blend(dest)));
        return {};
    }

    static string signedWord(const string &value) { return format("static_cast<int16_t>({})", value); }

    // Was der untere Befehl liefert
    struct Lower
    {
        Result vf;
        string vi, immediate, random, q, p, clip, jumpTo, cond, kicked;
        uint8_t qLatency = 0;
        BranchKind branch = NoBranch;
    };
    Lower lower(Block &b, const Pair &d, uint16_t pc)
    {
        Lower r;
        const Values &v = b.v;
        const uint32_t op = lowerOp(d);
        const int blend = Block::blend(d.lDest);
        const uint32_t firstLane = (d.lDest & 8u) ? 0u : (d.lDest & 4u) ? 1u : (d.lDest & 2u) ? 2u : 3u;
        const uint32_t fsf = (d.lowerWord >> 21) & 3u, ftf = (d.lowerWord >> 23) & 3u;
        const auto is = [&d](Core::Handler h)
        { return d.lower == h; };
        const auto laneOf = [&b](uint8_t reg, uint32_t lane)
        { return format("lane<{}>({})", lane, b.source(reg, 8u >> lane)); };
        const auto branchVi = [&b, &v](uint8_t reg)
        { return reg != 0u && reg == b.s.backup ? v.backup : v.vi[reg]; };

        if (!isLower(d))
            r.immediate = b.temp("float", format("clamp(asFloat({:#x}u))", d.lowerWord));
        else if (is(Core::nop))
            return r;
        else if (is(Core::lq))
            r.vf.vf = b.temp("__m128", format("load(data, {} + {})", v.vi[d.vis], d.imm));
        else if (is(Core::lqi))
        {
            r.vf.vf = b.temp("__m128", format("load(data, {})", v.vi[d.vis]));
            r.vi = signedWord(v.vi[d.vis] + " + 1");
        }
        else if (is(Core::lqd))
        {
            r.vi = d.vis == 0u ? "0" : b.temp("int32_t", signedWord(v.vi[d.vis] + " - 1"));
            r.vf.vf = b.temp("__m128", format("load(data, {})", r.vi));
        }
        else if (is(Core::sq))
            b.statement(format("store<{}>(data, {} + {}, {});", blend, v.vi[d.vit], d.imm, v.vf[d.lfs]));
        else if (is(Core::sqi))
        {
            b.statement(format("store<{}>(data, {}, {});", blend, v.vi[d.vit], v.vf[d.lfs]));
            r.vi = signedWord(v.vi[d.vit] + " + 1");
        }
        else if (is(Core::sqd))
        {
            r.vi = d.vit == 0u ? "0" : b.temp("int32_t", signedWord(v.vi[d.vit] + " - 1"));
            b.statement(format("store<{}>(data, {}, {});", blend, r.vi, v.vf[d.lfs]));
        }
        else if (is(Core::ilw))
            r.vi = format("loadInteger(data, {} + {}, {}u)", v.vi[d.vis], d.imm, firstLane);
        else if (is(Core::ilwr))
            r.vi = format("loadInteger(data, {}, {}u)", v.vi[d.vis], firstLane);
        else if (is(Core::isw) || is(Core::iswr))
            b.statement(format("store<{}>(data, {} + {}, broadcast({} & 0xFFFF));", blend, v.vi[d.vis], is(Core::isw) ? d.imm : 0, v.vi[d.vit]));
        else if (is(Core::iaddConst))
            r.vi = signedWord(format("{} + {}", v.vi[d.vis], d.imm));
        else if (is(Core::iadd) || is(Core::isub) || is(Core::iand) || is(Core::ior))
            r.vi = signedWord(format("{} {} {}", v.vi[d.vis], is(Core::iadd) ? "+" : is(Core::isub) ? "-" : is(Core::iand) ? "&" : "|", v.vi[d.vit]));
        else if (readsClip(d))
        {
            const uint32_t mask = d.lowerWord & 0xFFFFFFu;
            r.vi = op == 0x10u   ? format("{} == {:#x}u", v.clip, mask)
                   : op == 0x12u ? format("({} & {:#x}u) != 0u", v.clip, mask)
                   : op == 0x13u ? format("({} | {:#x}u) == 0xFFFFFFu", v.clip, mask)
                                 : format("static_cast<int32_t>({} & 0xFFFu)", v.clip);
        }
        else if (is(Core::fcset))
            r.clip = format("{:#x}u", d.lowerWord & 0xFFFFFFu);
        else if (readsMac(d))
        {
            const string x = format("({} & 0xFFFFu)", v.mac), m = format("(static_cast<uint32_t>({}) & 0xFFFFu)", v.vi[d.vis]);
            r.vi = op == 0x18u ? format("{} == {}", x, m) : signedWord(format("{} {} {}", x, op == 0x1Au ? "&" : "|", m));
        }
        else if (isBranch(d))
        {
            r.branch = branchKind(d);
            if (r.branch == Indirect)
                r.jumpTo = b.temp("uint32_t", format("(static_cast<uint32_t>({}) & 0x7FFu) * 8u", branchVi(d.vis)));
            if (r.branch == Conditional)
            {
                static constexpr const char *tests[4] = {"< 0", "> 0", "<= 0", ">= 0"};
                const string x = branchVi(d.vis);
                r.cond = b.temp("bool", op <= 0x29u ? format("{} {} {}", x, op == 0x28u ? "==" : "!=", branchVi(d.vit)) : format("{} {}", x, tests[op - 0x2Cu]));
            }
            if (op == 0x21u || op == 0x25u)
                r.vi = std::to_string(pc + 2);
        }
        else if (is(Core::move))
            r.vf = {v.vf[d.lfs], b.clean[d.lfs]};
        else if (is(Core::mr32))
            r.vf = {b.temp("__m128", format("_mm_permute_ps({}, 0x39)", v.vf[d.lfs])), ((b.clean[d.lfs] << 1) | (b.clean[d.lfs] >> 3)) & 15u};
        else if (is(Core::mfir))
            r.vf.vf = b.temp("__m128", format("broadcast({})", v.vi[d.vis]));
        else if (is(Core::mfp))
            r.vf.vf = b.temp("__m128", format("_mm_set1_ps({})", v.p));
        else if (is(Core::mtir))
            r.vi = signedWord(format("word<{}>({})", fsf, v.vf[d.lfs]));
        else if (is(Core::xtop))
            r.vi = "top";
        else if (is(Core::xitop))
            r.vi = "itop";
        else if (is(Core::rget) || is(Core::rnext))
        {
            if (is(Core::rnext))
                r.random = b.temp("uint32_t", format("((({0} << 1) ^ (({0} >> 4) & 1u) ^ (({0} >> 22) & 1u)) & 0x007FFFFFu) | 0x3F800000u", v.r));
            r.vf = {b.temp("__m128", format("broadcast(static_cast<int32_t>({}))", r.random.empty() ? v.r : r.random)), 15u};
        }
        else if (is(Core::rinit))
            r.random = b.temp("uint32_t", format("0x3F800000u | (static_cast<uint32_t>(word<{}>({})) & 0x007FFFFFu)", fsf, v.vf[d.lfs]));
        else if (is(Core::rxor))
            r.random = b.temp("uint32_t", format("0x3F800000u | (({} ^ static_cast<uint32_t>(word<{}>({}))) & 0x007FFFFFu)", v.r, fsf, v.vf[d.lfs]));
        else if (is(Core::divide<0x38>) || is(Core::divide<0x3A>))
        {
            const bool root = is(Core::divide<0x3A>);
            const string n = laneOf(d.lfs, fsf), t = laneOf(d.lft, ftf);
            r.q = b.temp("float", format("{}({}, {})", root ? "divideByRoot" : "divide", n, t));
            r.qLatency = root ? 13 : 7;
        }
        else if (is(Core::divide<0x39>))
        {
            r.q = b.temp("float", format("squareRoot({})", laneOf(d.lft, ftf)));
            r.qLatency = 7;
        }
        else if (is(Core::xgkick))
        {
            b.flushCycles();
            r.kicked = b.temp("int32_t", format("frame.kick(static_cast<uint32_t>({}) & 0x3FFu)", v.vi[d.vis]));
            b.statement(format("kickFree = cycle + {} / 8 - 1;", r.kicked)); // PATH1: ein Qword je zwei Takte
        }
        else if (is(Core::efu))
            r.p = b.temp("float", format("frame.efu({:#x}u, {})", d.lowerWord, v.vf[d.lfs]));
        else
            throw std::runtime_error(format("Paar {:#x}: unterer Befehl {:#x} fehlt", pc * 8, d.lowerWord));
        return r;
    }

    // Führt ein Paar aus. false: Der Block ist zu Ende.
    bool pair(Block &b)
    {
        static constexpr uint8_t kFmac = 4;
        State &s = b.s;
        Values &v = b.v;
        const uint16_t pc = s.pc;
        if (unsupported(s))
        {
            // Mitten in einem Sprung kann der Interpreter nicht einsteigen.
            if (s.branch != NoBranch || s.ending)
                throw std::runtime_error(format("Paar {:#x}: Sprung oder Ende im Delay-Slot", pc * 8));
            b.flushCycles();
            b.statement(b.leave(std::to_string(pc * 8), false));
            return false;
        }
        const Pair &d = code[pc];

        if ((d.special & Core::SpecialXgkick) != 0u && !s.kickReady)
        {
            // Wie lange PATH1 noch belegt ist, zeigt sich erst beim Lauf.
            b.flushCycles();
            const uint32_t most = std::max(longest(s), 1u);
            string cases;
            for (uint32_t by = 1; by <= most; ++by)
            {
                Block later = b;
                later.s = aged(later.s, by);
                later.s.kickReady = true;
                later.land();
                cases += format("{} {} ", by == most ? string("default:") : format("case {}:", by), later.jump(pc));
            }
            b.statement(format("if (const int32_t busy = kickFree - cycle; busy > 0) {{ cycle = kickFree; switch (busy) {{ {}}} }}", cases));
            Block now = b;
            now.s.kickReady = true;
            b.statement(now.jump(pc));
            return false;
        }
        s.kickReady = false;
        b.wait(waitCycles(s));

        string macValue, clipValue, accValue;
        const Result up = upper(b, d, macValue, clipValue, accValue);
        const Lower low = lower(b, d, pc);

        // Erst jetzt eintragen, beide Hälften haben den alten Stand gelesen.
        const string backup = v.vi[d.delayReg];
        b.setVf(d.uOut, up.vf, d.uDest, up.clean);
        if (!d.dropLower)
            b.setVf(d.lOut, low.vf.vf, d.lDest, low.vf.clean);
        if (!accValue.empty())
            v.acc = accValue;
        if (!low.vi.empty() && d.viWrite != 0u && d.viWrite < 16u)
        {
            v.vi[d.viWrite] = b.temp("int32_t", low.vi);
            s.vi[d.viWrite] = d.viLatency;
        }
        if (!low.immediate.empty())
            v.i = low.immediate;
        if (!low.random.empty())
            v.r = low.random;
        if (!macValue.empty())
        {
            v.macNext.push_back(macValue);
            s.mac.push_back(kFmac);
        }
        if (!low.clip.empty()) // FCSET verdrängt ein CLIP im selben Paar
            clipValue = low.clip;
        if (!clipValue.empty())
        {
            v.workingClip = clipValue;
            v.clipNext.push_back(clipValue);
            s.clip.push_back(kFmac);
        }
        if (low.qLatency != 0u)
        {
            v.qNext = low.q;
            s.q = low.qLatency;
        }
        if (!low.p.empty())
        {
            v.pNext.push_back(low.p);
            s.p.push_back(efuLatency(d));
            s.efuFree = static_cast<uint8_t>(efuLatency(d) - 1u);
        }
        s.backup = d.delayReg;
        v.backup = backup;
        for (uint32_t c = 0; c < 4u; ++c)
        {
            if ((d.lLanes & (8u >> c)) != 0u && d.lDst < 32u)
                s.vf[d.lDst][c] = kFmac;
            if ((d.uLanes & (8u >> c)) != 0u && d.uDst < 32u)
                s.vf[d.uDst][c] = kFmac;
        }

        // Weiter zum nächsten Paar
        const BranchKind pending = s.branch;
        const uint16_t target = s.target, branchPc = s.branchPc;
        const string cond = v.cond, jumpTo = v.jumpTo;
        const bool ended = s.ending;
        s.branch = low.branch;
        s.target = low.branch == Always || low.branch == Conditional ? branchTarget(pc) : 0;
        s.branchPc = low.branch == Indirect ? pc : 0;
        if (low.branch == Conditional)
            v.cond = low.cond;
        if (low.branch == Indirect)
            v.jumpTo = low.jumpTo;
        s.ending = d.eBit;
        s.pc = static_cast<uint16_t>((pc + 1) & (Core::kPairs - 1));
        b.wait(1);

        const auto goTo = [&](uint16_t to)
        {
            Block next = b;
            next.s.pc = to;
            return next.jump(pc);
        };
        const bool split = leaders.contains(s.pc) && s.branch == NoBranch && !s.ending;
        if (pending != NoBranch || ended || split || !low.kicked.empty())
            b.flushCycles();
        if (!low.kicked.empty()) // fehlerhaftes Paket: wie der Interpreter anhalten
            b.statement(format("if ({} < 0) {}", low.kicked, b.leave(std::to_string(s.pc * 8), true)));
        if (ended)
        {
            b.statement(b.leave(std::to_string(s.pc * 8), true));
            return false;
        }
        switch (pending)
        {
        case Always:
            b.statement(goTo(target));
            return false;
        case Conditional:
            b.statement(format("if ({}) {}", cond, goTo(target)));
            b.statement(goTo(s.pc));
            return false;
        case Indirect:
        {
            string cases;
            if (const auto it = returns.find(branchPc); it != returns.end())
                for (uint16_t to : it->second)
                    cases += format("case {}: {} ", to * 8, goTo(to));
            b.statement(format("switch ({}) {{ {}default: {} }}", jumpTo, cases, b.leave(jumpTo, false)));
            return false;
        }
        default: break;
        }
        if (split)
            b.statement(goTo(s.pc));
        return !split;
    }

    string block(int id)
    {
        const Version from = versions[static_cast<size_t>(id)];
        Block b{*this, from.state, from.clean, homeValues(from.state)};
        while (pair(b)) {}
        return format("L{}: // {:#06x}\n    {{\n{}    }}\n", id, from.state.pc * 8, b.text);
    }

    // false, wenn die Daten kein Mikroprogramm sind, sondern nur zufällig wie ein MPG-Kopf aussehen
    bool load(const vector<uint8_t> &image, uint32_t size)
    {
        const auto decoder = std::make_unique<VU1Interpreter>();
        bool ends = false;
        for (uint32_t pc = 0; pc < size; pc += 8u)
        {
            uint64_t raw;
            std::memcpy(&raw, image.data() + pc, 8u);
            code.push_back(Core::decode(decoder->decodeInstructionPair(image.data(), pc), raw));
            if (code.back().reserved)
                return false;
            ends |= code.back().eBit;
        }
        return ends;
    }

    string translate(const string &name)
    {
        collectReturns();
        findEntries();
        Clean raw{};
        raw[0] = 15;
        std::map<uint16_t, int> entryIds;
        for (uint16_t pc : entries)
        {
            State s;
            s.pc = pc;
            entryIds[pc] = versionFor(s, raw);
        }
        // Wiederholen, bis die Blöcke und ihre sauberen Lanes feststehen.
        string text;
        do
        {
            changed = false;
            text.clear();
            for (size_t n = 0; n < versions.size(); ++n)
                text += block(static_cast<int>(n));
            if (versions.size() > 20000u)
                throw std::runtime_error("zu viele Blockfassungen");
        } while (changed);

        string out = format("static VU1StaticResult {}(VU1StaticFrame &frame)\n{{\n", name);
        out += "    VU1State &st = frame.state;\n    uint8_t *const data = frame.data;\n"
               "    const __m128 v0 = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f);\n";
        for (uint32_t r = 1; r < 32u; ++r)
            out += format("    __m128 v{0} = _mm_loadu_ps(st.vf[{0}]);\n", r);
        for (uint32_t r = 1; r < 16u; ++r)
            out += format("    int32_t i{0} = st.vi[{0}];\n", r);
        out += "    __m128 acc = operand(_mm_loadu_ps(st.acc));\n"
               "    float q = clamp(st.q), qNext = q, p = st.p, immediate = clamp(st.i);\n"
               "    uint32_t random = st.r, mac = st.mac, clip = st.clip, workingClip = clip;\n"
               "    const int32_t top = static_cast<int32_t>(st.top & 0x3FFu), itop = static_cast<int32_t>(st.itop & 0x3FFu);\n"
               "    int32_t backup = 0, cycle = 0, kickFree = 0;\n"
               "    bool cond = false;\n"
               "    uint32_t jumpTo = 0, exitPc = 0;\n"
               "    float pNext0 = 0, pNext1 = 0, pNext2 = 0;\n"
               "    uint32_t macNext0 = 0, macNext1 = 0, macNext2 = 0, macNext3 = 0, clipNext0 = 0, clipNext1 = 0, clipNext2 = 0, clipNext3 = 0;\n"
               "    VU1StaticResult result = VU1StaticResult::Done;\n\n"
               "    switch (st.pc)\n    {\n";
        for (const auto &[pc, id] : entryIds)
            out += format("    case {:#x}: goto L{};\n", pc * 8, id);
        out += "    default: return VU1StaticResult::NoEntry;\n    }\n\n" + text + "leave:\n";
        for (uint32_t r = 1; r < 32u; ++r)
            out += format("    _mm_storeu_ps(st.vf[{0}], v{0});\n", r);
        for (uint32_t r = 1; r < 16u; ++r)
            out += format("    st.vi[{0}] = i{0};\n", r);
        return out + "    _mm_storeu_ps(st.acc, acc);\n    st.q = q;\n    st.p = p;\n    st.i = immediate;\n    st.r = random;\n"
                     "    st.mac = mac;\n    st.clip = clip;\n    st.pc = exitPc;\n    frame.cycles = cycle;\n    return result;\n}\n\n";
    }
};

// Hängt die aufeinanderfolgenden MPG-Pakete eines Programms aneinander; next zeigt danach hinter das letzte.
static vector<uint8_t> readProgram(const vector<uint8_t> &elf, size_t at, size_t &next)
{
    vector<uint8_t> image;
    const auto word = [&elf](size_t offset)
    {
        uint32_t v = 0;
        if (offset + 4u <= elf.size())
            std::memcpy(&v, elf.data() + offset, 4u);
        return v;
    };
    next = at;
    for (;;)
    {
        size_t tag = next;
        for (int skip = 0; skip < 4 && !image.empty() && (word(tag) >> 24) != 0x4Au; ++skip) // NOPs und DMA-Ausrichtung
            tag += 4u;
        const uint32_t w = word(tag);
        const size_t bytes = (((w >> 16) & 0xFFu) != 0u ? (w >> 16) & 0xFFu : 256u) * 8u;
        if ((w >> 24) != 0x4Au || (w & 0xFFFFu) != image.size() / 8u || tag + 4u + bytes > elf.size() || image.size() + bytes > 0x4000u)
            return image;
        image.insert(image.end(), elf.begin() + static_cast<ptrdiff_t>(tag + 4u), elf.begin() + static_cast<ptrdiff_t>(tag + 4u + bytes));
        next = tag + 4u + bytes;
    }
}

int main(int argc, char **argv)
try
{
    if (argc != 3)
        throw std::runtime_error("Aufruf: vu1_recomp <td3.elf> <ausgabe.cpp>");
    std::ifstream in(argv[1], std::ios::binary);
    const vector<uint8_t> elf((std::istreambuf_iterator<char>(in)), {});

    string body, table;
    int count = 0;
    for (size_t at = 0; at + 8u < elf.size(); at += 4u)
    {
        if (elf[at + 3u] != 0x4Au || elf[at] != 0u || elf[at + 1u] != 0u)
            continue;
        size_t next = at;
        vector<uint8_t> image = readProgram(elf, at, next);
        const uint32_t size = static_cast<uint32_t>(image.size());
        image.resize(0x4000u);
        VU1Translator t;
        if (size < 512u || !t.load(image, size))
            continue;
        const string name = format("program{}", count++);
        body += format("// ELF-Offset {:#x}, {} Paare\n", at, size / 8u) + t.translate(name);
        // Das Spiel lädt abschließende NOPs nicht immer mit hoch; zur Erkennung zählen sie deshalb nicht.
        uint32_t known = size;
        while (known > 8u && t.code[known / 8u - 1u].raw == 0x000002FF8000033Cull)
            known -= 8u;
        table += format("    {{{}u, {:#x}ull, {}}},\n", known, vu1CodeHash(image.data(), known), name);
        std::cout << format("{}: Offset {:#x}, {} Paare, {} Einstiege, {} Blockfassungen\n", name, at, size / 8u, t.entries.size(), t.versions.size());
        at = next - 4u;
    }
    if (count == 0)
        throw std::runtime_error("keine Mikroprogramme gefunden");
    std::ofstream(argv[2], std::ios::binary)
        << "// Erzeugt von tools/vu1_recomp, nicht von Hand ändern.\n#include \"runtime/ps2_vu1_static.h\"\n\n"
           "#pragma clang fp contract(off)\n"
           "#pragma clang diagnostic ignored \"-Wunused-label\"\n"
           "#pragma clang diagnostic ignored \"-Wunused-variable\"\n"
           "#pragma clang diagnostic ignored \"-Wunused-but-set-variable\"\n"
           "using namespace vu1static;\nstatic constexpr int32_t kMaxCycles = 1 << 26;\n\n"
        << body << "static const VU1StaticProgram programs[] = {\n"
        << table << "};\nstatic const bool registered = (registerVU1StaticPrograms(programs), true);\n";
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << "vu1_recomp: " << e.what() << '\n';
    return 1;
}
