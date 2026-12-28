// PhotonicNetwork.cpp
#include "PhotonicNetwork.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace ofd {
namespace optics {

namespace {

const double kPi = 3.14159265358979323846;
const cplx kJ(0.0, 1.0);

} // namespace

int partPortCount(PartKind k)
{
    switch (k) {
    case PartKind::Unknown:     return 0;
    case PartKind::Terminal:    return 1;
    case PartKind::Splitter:    return 3;
    case PartKind::Coupler:
    case PartKind::Mzi:
    case PartKind::RingAddDrop: return 4;
    default:                    return 2;
    }
}

const char *partPortName(PartKind k, int slot)
{
    static const char *const two[] = { "in", "out" };
    static const char *const ring[] = { "in", "thru" };
    static const char *const split[] = { "in", "out1", "out2" };
    static const char *const four[] = { "in1", "in2", "out1", "out2" };
    static const char *const ring4[] = { "in", "add", "thru", "drop" };
    if (slot < 0 || slot >= partPortCount(k)) return "";
    switch (k) {
    case PartKind::Terminal:    return "";
    case PartKind::Splitter:    return split[slot];
    case PartKind::Coupler:
    case PartKind::Mzi:         return four[slot];
    case PartKind::RingAllPass: return ring[slot];
    case PartKind::RingAddDrop: return ring4[slot];
    default:                    return two[slot];
    }
}

bool partUsesLength(PartKind k)
{
    return k == PartKind::Waveguide || k == PartKind::Mzi
           || k == PartKind::RingAllPass || k == PartKind::RingAddDrop;
}

bool partUsesRatio(PartKind k)
{
    return k == PartKind::Reflector || k == PartKind::Splitter
           || k == PartKind::Coupler || k == PartKind::RingAllPass
           || k == PartKind::RingAddDrop;
}

bool partUsesPhase(PartKind k)
{
    return k == PartKind::Phase || k == PartKind::Mzi;
}

std::vector<cplx> partMatrix(const NetPart &p, const Waveguide &wg, double lambda_nm)
{
    const int n = partPortCount(p.kind);
    std::vector<cplx> s(static_cast<size_t>(n * n));
    const auto put = [&](int a, int b, cplx v) {      // 相反: 両向きに同じ値
        s[size_t(a * n + b)] = v;
        s[size_t(b * n + a)] = v;
    };
    const double t = std::sqrt(1.0 - p.ratio), k = std::sqrt(p.ratio);
    switch (p.kind) {
    case PartKind::Unknown:
    case PartKind::Terminal:
        break;
    case PartKind::Waveguide:
        put(0, 1, wg.transfer(lambda_nm, p.length_um));
        break;
    case PartKind::Phase:
        put(0, 1, std::exp(-kJ * p.phase_rad));
        break;
    case PartKind::Loss:
        put(0, 1, 1.0);
        break;
    case PartKind::Reflector:                         // 反射 r、透過 −j√(1−R)
        put(0, 0, k);
        put(1, 1, k);
        put(0, 1, -kJ * t);
        break;
    case PartKind::Splitter:
        put(0, 1, k);
        put(0, 2, t);
        break;
    case PartKind::Coupler:
        put(0, 2, t);
        put(1, 3, t);
        put(0, 3, -kJ * k);
        put(1, 2, -kJ * k);
        break;
    case PartKind::Mzi: {
        // 等分の結合器 C を両端に: C · diag(a1, a2) · C
        const cplx a1 = std::exp(-kJ * p.phase_rad);
        const cplx a2 = wg.transfer(lambda_nm, p.length_um);
        put(0, 2, 0.5 * (a1 - a2));
        put(1, 3, 0.5 * (a2 - a1));
        put(0, 3, -0.5 * kJ * (a1 + a2));
        put(1, 2, -0.5 * kJ * (a1 + a2));
        break;
    }
    case PartKind::RingAllPass:
    case PartKind::RingAddDrop: {
        RingResonator r;
        r.wg = wg;
        r.radius_um = p.length_um / (2.0 * kPi);
        r.kappa1 = k;
        r.kappa2 = p.kind == PartKind::RingAddDrop ? k : 0.0;
        if (p.kind == PartKind::RingAllPass) {
            put(0, 1, r.through(lambda_nm));
        } else {
            put(0, 2, r.through(lambda_nm));
            put(1, 3, r.through(lambda_nm));
            put(0, 3, r.drop(lambda_nm));
            put(1, 2, r.drop(lambda_nm));
        }
        break;
    }
    }
    const double keep = std::pow(10.0, -p.loss_dB / 20.0);
    for (cplx &v : s) v *= keep;
    return s;
}

std::vector<int> assignPorts(PartKind kind, const std::vector<std::string> &names)
{
    const int n = partPortCount(kind);
    std::vector<int> out(names.size(), -1);
    if (n <= 2) {
        for (size_t i = 0; i < names.size() && int(i) < n; ++i) out[i] = int(i);
        // out と書いてある方を後ろに置く (結果は同じだが表示が自然になる)
        if (n == 2 && names.size() >= 2 && names[0].compare(0, 3, "out") == 0)
            std::swap(out[0], out[1]);
        return out;
    }
    for (size_t i = 0; i < names.size(); ++i) {
        std::string s;
        for (char c : names[i]) s += char(std::tolower(static_cast<unsigned char>(c)));
        if (s.compare(0, 4, "opt_") == 0) s = s.substr(4);
        int slot = -1;
        for (int k = 0; k < n; ++k)
            if (s == partPortName(kind, k)) slot = k;
        if (slot < 0 && (s == "through" || s == "pass")
            && kind == PartKind::RingAddDrop)
            slot = 2;
        if (slot < 0 && s == "in1" && kind == PartKind::Splitter) slot = 0;
        if (slot < 0 && s == "in" && kind != PartKind::Splitter) slot = 0;
        // 末尾の番号 1〜n
        const bool oName = s.size() == 2 && s[0] == 'o';
        const char d = s.empty() ? '\0' : s.back();
        const int num = d - '1';
        if (slot < 0 && num >= 0 && num < n && (oName || s.size() == 1)) {
            static const int clockwise[4] = { 0, 1, 3, 2 };   // o3 = 右上, o4 = 右下
            static const int ringCw[4] = { 0, 3, 1, 2 };      // o2 = 左上 = drop
            if (kind == PartKind::Splitter) slot = num;
            else if (kind == PartKind::RingAddDrop) slot = oName ? ringCw[num] : -1;
            else slot = oName ? clockwise[num] : num;
        }
        // SiEPIC の a1, a2 (入る側) / b1, b2 (出る側)
        if (slot < 0 && s.size() == 2 && (num == 0 || num == 1)
            && kind != PartKind::RingAddDrop) {
            const int in = kind == PartKind::Splitter ? 1 : 2;
            if (s[0] == 'a' && num < in) slot = num;
            if (s[0] == 'b') slot = in + num;
        }
        out[i] = slot;
    }
    return out;
}

bool PhotonicNetwork::build(const std::vector<NetPart> &parts,
                            const std::vector<NetJoint> &joints, std::string *why)
{
    const auto fail = [&](const std::string &s) {
        if (why) *why = s;
        m_parts.clear();
        m_first.clear();
        m_peer.clear();
        m_open = 0;
        return false;
    };
    m_parts = parts;
    m_first.assign(parts.size(), 0);
    int total = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        const NetPart &p = parts[i];
        const bool ok = p.kind != PartKind::Unknown && std::isfinite(p.length_um)
                        && std::isfinite(p.phase_rad) && p.length_um >= 0.0
                        && p.loss_dB >= 0.0 && std::isfinite(p.loss_dB)
                        && p.ratio >= 0.0 && p.ratio <= 1.0
                        // 周長 0 のリングは素子として意味を持たない
                        && (p.length_um > 0.0 || (p.kind != PartKind::RingAllPass
                                                  && p.kind != PartKind::RingAddDrop));
        if (!ok) return fail(p.name);
        m_first[i] = total;
        total += partPortCount(p.kind);
    }
    m_peer.assign(size_t(total), -1);
    for (const NetJoint &j : joints) {
        const int np = int(parts.size());
        if (j.partA < 0 || j.partA >= np || j.partB < 0 || j.partB >= np)
            return fail("?");
        const auto bad = [&](int part, int port) {
            return port < 0 || port >= partPortCount(parts[size_t(part)].kind)
                   || m_peer[size_t(m_first[size_t(part)] + port)] >= 0;
        };
        if (bad(j.partA, j.portA)) return fail(parts[size_t(j.partA)].name);
        const int a = m_first[size_t(j.partA)] + j.portA;
        const int b = j.portB < 0 ? -1 : m_first[size_t(j.partB)] + j.portB;
        if (bad(j.partB, j.portB) || a == b) return fail(parts[size_t(j.partB)].name);
        m_peer[size_t(a)] = b;
        m_peer[size_t(b)] = a;
    }
    m_open = 0;
    for (size_t i = 0; i < parts.size(); ++i)
        if (parts[i].kind != PartKind::Terminal)
            for (int k = 0; k < partPortCount(parts[i].kind); ++k)
                m_open += m_peer[size_t(m_first[i] + k)] < 0;
    return true;
}

std::vector<cplx> PhotonicNetwork::solve(const Waveguide &wg, double lambda_nm,
                                         int input) const
{
    const int n = ports();
    if (input < 0 || input >= int(m_parts.size())
        || m_parts[size_t(input)].kind != PartKind::Terminal)
        return {};
    // (I − S C) b = s。右端の列に s を置く
    const int w = n + 1;
    std::vector<cplx> m(static_cast<size_t>(n) * static_cast<size_t>(w));
    std::vector<int> last(static_cast<size_t>(n), n);     // 行ごとの最後の非零の列 (s を除く)
    for (int i = 0; i < n; ++i) m[size_t(i) * size_t(w) + size_t(i)] = 1.0;
    for (size_t e = 0; e < m_parts.size(); ++e) {
        const int np = partPortCount(m_parts[e].kind), f = m_first[e];
        const std::vector<cplx> s = partMatrix(m_parts[e], wg, lambda_nm);
        for (int r = 0; r < np; ++r)
            for (int c = 0; c < np; ++c) {
                const int peer = m_peer[size_t(f + c)];
                if (peer >= 0)
                    m[size_t(f + r) * size_t(w) + size_t(peer)] -= s[size_t(r * np + c)];
            }
    }
    m[size_t(m_first[size_t(input)]) * size_t(w) + size_t(n)] = 1.0;
    for (int i = 0; i < n; ++i) {
        int l = n - 1;
        while (l > i && m[size_t(i) * size_t(w) + size_t(l)] == cplx()) --l;
        last[size_t(i)] = l;
    }

    // 部分ピボットの消去。0 は飛ばす (回路の行列はほとんどが 0)
    for (int k = 0; k < n; ++k) {
        int p = k;
        double best = 0.0;
        for (int i = k; i < n; ++i) {
            const double v = std::abs(m[size_t(i) * size_t(w) + size_t(k)]);
            if (v > best) { best = v; p = i; }
        }
        if (!(best > 1e-13)) return {};      // 損失の無い共振にちょうど乗った
        cplx *rk = &m[size_t(k) * size_t(w)];
        if (p != k) {
            std::swap_ranges(rk, rk + w, &m[size_t(p) * size_t(w)]);
            std::swap(last[size_t(k)], last[size_t(p)]);
        }
        for (int i = k + 1; i < n; ++i) {
            cplx *ri = &m[size_t(i) * size_t(w)];
            if (ri[k] == cplx()) continue;
            const cplx g = ri[k] / rk[k];
            for (int j = k; j <= last[size_t(k)]; ++j) ri[j] -= g * rk[j];
            ri[n] -= g * rk[n];
            last[size_t(i)] = std::max(last[size_t(i)], last[size_t(k)]);
        }
    }
    std::vector<cplx> b(static_cast<size_t>(n));
    for (int i = n - 1; i >= 0; --i) {
        const cplx *ri = &m[size_t(i) * size_t(w)];
        cplx v = ri[n];
        for (int j = i + 1; j <= last[size_t(i)]; ++j) v -= ri[j] * b[size_t(j)];
        b[size_t(i)] = v / ri[i];
    }
    std::vector<cplx> out(m_parts.size());
    for (size_t e = 0; e < m_parts.size(); ++e) {
        if (m_parts[e].kind != PartKind::Terminal) continue;
        const int peer = m_peer[size_t(m_first[e])];
        if (peer >= 0) out[e] = b[size_t(peer)];
    }
    return out;
}

} // namespace optics
} // namespace ofd
