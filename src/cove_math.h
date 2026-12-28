#pragma once
// Small, bounded expression grammar. No script engine, commands or file access.
#include <string>
#include <cmath>
#include <cwchar>
#include <optional>
#include <sstream>
#include <iomanip>
namespace cove {
class Expression {
    const wchar_t *at;
    bool ok = true;
    bool Take(wchar_t ch) {
        while (*at == L' ')
            ++at;
        if (*at != ch)
            return false;
        ++at;
        return true;
    }
    double Value() {
        double v;
        if (Take(L'-'))
            return -Value();
        if (Take(L'+'))
            return Value();
        if (Take(L'(')) {
            v = Sum();
            if (!Take(L')'))
                ok = false;
        } else {
            if (!(*at >= L'0' && *at <= L'9') && *at != L'.') {
                ok = false;
                return 0;
            }
            wchar_t *end = nullptr;
            v = std::wcstod(at, &end);
            if (end == at || !std::isfinite(v))
                ok = false;
            at = end;
        }
        return Take(L'%') ? v / 100 : v;
    }
    double Product() {
        double a = Value();
        while (ok) {
            if (Take(L'*') || Take(L'×'))
                a *= Value();
            else if (Take(L'/') || Take(L'÷')) {
                double b = Value();
                if (!b)
                    ok = false;
                else
                    a /= b;
            } else
                break;
        }
        return a;
    }
    double Sum() {
        double a = Product();
        while (ok) {
            if (Take(L'+'))
                a += Product();
            else if (Take(L'-'))
                a -= Product();
            else
                break;
        }
        return a;
    }

  public:
    std::optional<double> Compute(std::wstring s) {
        if (s.empty() || s.size() > 120)
            return {};
        auto of = s.find(L"% of ");
        if (of != s.npos)
            s.replace(of, 5, L"%*");
        at = s.c_str();
        ok = true;
        double v = Sum();
        if (!ok || !std::isfinite(v))
            return {};
        if (!*at)
            return v;
        std::wistringstream units(at);
        std::wstring from, to, word, rest;
        if (!(units >> from >> word >> to) || word != L"to" || units >> rest)
            return {};
        if (from == L"c" && to == L"f")
            return v * 1.8 + 32;
        if (from == L"f" && to == L"c")
            return (v - 32) / 1.8;
        struct Unit {
            const wchar_t *symbol;
            int dim;
            double factor;
        };
        constexpr Unit scale[] = {
            {L"mm", 0, .001},          {L"cm", 0, .01},      {L"m", 0, 1},     {L"km", 0, 1000}, {L"ft", 0, .3048},
            {L"in", 0, .0254},         {L"mi", 0, 1609.344}, {L"kg", 1, 1},    {L"g", 1, .001},  {L"lb", 1, .45359237},
            {L"oz", 1, .028349523125}, {L"ms", 2, .001},     {L"s", 2, 1},     {L"min", 2, 60},  {L"h", 2, 3600},
            {L"d", 2, 86400},          {L"kb", 3, 1},        {L"mb", 3, 1000}, {L"gb", 3, 1e6},  {L"tb", 3, 1e9}};
        for (auto &a : scale)
            if (from == a.symbol)
                for (auto &b : scale)
                    if (to == b.symbol && a.dim == b.dim)
                        return v * a.factor / b.factor;
        return {};
    }
};
inline std::wstring Result(double value) {
    std::wostringstream str;
    str << std::setprecision(12) << value;
    return str.str();
}
} // namespace cove
