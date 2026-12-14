// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "AutomationClip.h"
#include "EffectParameters.h"
#include "Project.h"
#include "../hexion/Patch.h"
#include "../plugins/HostedProcessor.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace musika::engine
{
namespace
{
double sanitizeFinite(double v, double fallback = 0.0) noexcept
{
    return std::isfinite(v) ? v : fallback;
}

double altSingleCurveWarp(double u, double tau) noexcept
{
    if (std::abs(tau) < 0.01)
        return u;
    const double expFull = std::pow(10.0, 2.0 * tau);
    const double denom = expFull - 1.0;
    if (!std::isfinite(denom) || std::abs(denom) < 1.0e-12)
        return u;
    const double num = std::pow(10.0, 2.0 * tau * u) - 1.0;
    return sanitizeFinite(num / denom, u);
}

double singleCurveWarp(double u, double tau) noexcept
{
    const double p = std::pow(2.0, 4.0 * tau);
    if (!std::isfinite(p) || p <= 0.0)
        return u;
    return tau >= 0.0 ? std::pow(u, p) : 1.0 - std::pow(1.0 - u, 1.0 / p);
}

juce::var encodeTarget(const AutomationTarget& t)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("domain", static_cast<int>(t.domain));
    obj->setProperty("objectId", t.objectId);
    obj->setProperty("slotIndex", t.slotIndex);
    obj->setProperty("paramIndex", t.paramIndex);
    obj->setProperty("auxIndex", t.auxIndex);
    if (t.displayName.isNotEmpty())
        obj->setProperty("displayName", t.displayName);
    return juce::var(obj);
}

bool readFiniteDouble(const juce::var& v, double minVal, double maxVal, double& out)
{
    if (!(v.isDouble() || v.isInt() || v.isInt64()))
        return false;
    const double d = static_cast<double>(v);
    if (!std::isfinite(d) || d < minVal || d > maxVal)
        return false;
    out = d;
    return true;
}

bool readIntRange(const juce::var& v, int minVal, int maxVal, int& out)
{
    double d {};
    if (!readFiniteDouble(v, static_cast<double>(minVal), static_cast<double>(maxVal), d))
        return false;
    if (d != std::floor(d))
        return false;
    out = static_cast<int>(d);
    return true;
}

bool decodeTarget(const juce::var& v, AutomationTarget& out)
{
    if (!v.isObject())
        return false;
    int domain {};
    int objectId {};
    int slotIndex { -1 };
    int paramIndex {};
    int auxIndex { -1 };
    if (!readIntRange(v.getProperty("domain", {}), 0, static_cast<int>(AutomationDomain::transportBpm), domain)
        || !readIntRange(v.getProperty("objectId", 0), -1, maxId, objectId)
        || !readIntRange(v.getProperty("slotIndex", -1), -1, maxEffects - 1, slotIndex)
        || !readIntRange(v.getProperty("paramIndex", 0), 0, 100000, paramIndex)
        || !readIntRange(v.getProperty("auxIndex", -1), -1, maxBusCount, auxIndex))
        return false;
    const auto dom = static_cast<AutomationDomain>(domain);
    if ((dom == AutomationDomain::busEffect || dom == AutomationDomain::vst3Effect)
        && (slotIndex < 0 || slotIndex >= maxEffects))
        return false;
    out.domain = dom;
    out.objectId = objectId;
    out.slotIndex = slotIndex;
    out.paramIndex = paramIndex;
    out.auxIndex = auxIndex;
    out.displayName = v.getProperty("displayName", {}).toString().substring(0, 200);
    return true;
}

void rdpDecimate(const std::vector<AutomationNode>& src, std::size_t first, std::size_t last,
                 double epsilon, std::vector<bool>& keep)
{
    if (last <= first + 1)
        return;
    const double t0 = static_cast<double>(src[first].tick);
    const double t1 = static_cast<double>(src[last].tick);
    const double v0 = src[first].value;
    const double v1 = src[last].value;
    const double dt = t1 - t0;

    double maxErr = -1.0;
    std::size_t maxIdx = first;
    for (std::size_t i = first + 1; i < last; ++i)
    {
        const double interp = dt > 1.0e-9
            ? v0 + (v1 - v0) * ((static_cast<double>(src[i].tick) - t0) / dt)
            : 0.5 * (v0 + v1);
        const double err = std::abs(src[i].value - interp);
        if (err > maxErr)
        {
            maxErr = err;
            maxIdx = i;
        }
    }
    if (maxErr > epsilon && maxIdx > first && maxIdx < last)
    {
        keep[maxIdx] = true;
        rdpDecimate(src, first, maxIdx, epsilon, keep);
        rdpDecimate(src, maxIdx, last, epsilon, keep);
    }
}

AutomatableParamDescriptor makeDescriptor(const AutomationTarget& target, const juce::String& category,
                                          const juce::String& name, const juce::String& unit,
                                          double minVal, double maxVal, double defaultVal, double step = 0.0,
                                          bool logarithmic = false, bool discrete = false,
                                          const juce::String& choices = {})
{
    AutomatableParamDescriptor d;
    d.target = target;
    d.target.displayName = category + ": " + name;
    d.category = category;
    d.name = name;
    d.unit = unit;
    d.minValue = minVal;
    d.maxValue = maxVal;
    d.defaultValue = std::clamp(sanitizeFinite(defaultVal, minVal), minVal, maxVal);
    d.step = step;
    d.logarithmic = logarithmic;
    d.discrete = discrete;
    d.choices = choices;
    return d;
}

AutomatableParamDescriptor effectParamDescriptor(const AutomationTarget& target, const juce::String& category,
                                                   ProcessorKind kind, int specIdx, float currentValue)
{
    const auto specs = effectParameters(kind);
    const auto& spec = specs[static_cast<std::size_t>(specIdx)];
    bool discrete = false;
    juce::String choices;
    if (kind == ProcessorKind::filter && specIdx == lowpass::slope)
    {
        discrete = true;
        choices = "6 dB/oct|12 dB/oct|24 dB/oct";
    }
    else if (kind == ProcessorKind::delay && specIdx == delay::sync)
    {
        discrete = true;
        choices = "ms|Tempo sync";
    }
    else if (kind == ProcessorKind::delay && specIdx == delay::division)
    {
        discrete = true;
        choices = "1/32|1/16|1/8|1/8 dotted|1/4|1/4 dotted|1/2";
    }
    return makeDescriptor(target, category, spec.name, spec.unit,
                          spec.minimum, spec.maximum, currentValue,
                          spec.step, spec.logarithmic, discrete, choices);
}

class FormulaParser
{
public:
    static constexpr int maxExprLength = 256;
    static constexpr int maxDepth = 32;

    FormulaParser(const juce::String& text, AutomationFormulaBytecode& out, juce::String& err)
        : src(text.toRawUTF8()),
          len(static_cast<std::size_t>(text.getNumBytesAsUTF8())),
          charLength(text.length()),
          bytecode(out),
          error(err)
    {
        bytecode = {};
        bytecode.valid = false;
    }

    bool parse()
    {
        if (charLength > maxExprLength)
        {
            error = "Formula exceeds maximum length (256 characters).";
            return false;
        }
        skipWs();
        if (pos >= len)
        {
            error = "Formula cannot be empty.";
            return false;
        }
        if (!parseComparison(0))
            return false;
        skipWs();
        if (pos < len)
        {
            error = "Unexpected trailing characters in formula.";
            return false;
        }
        if (!validateStack())
            return false;
        bytecode.valid = true;
        error.clear();
        return true;
    }

private:
    using OpCode = AutomationFormulaBytecode::OpCode;

    bool checkDepth(int depth)
    {
        if (depth > maxDepth)
        {
            error = "Formula exceeds maximum recursion depth (32).";
            return false;
        }
        return true;
    }

    void skipWs() noexcept
    {
        while (pos < len && std::isspace(static_cast<unsigned char>(src[pos])))
            ++pos;
    }

    bool matchStr(const char* s) noexcept
    {
        skipWs();
        const std::size_t n = std::strlen(s);
        if (pos + n > len)
            return false;
        if (std::strncmp(src + pos, s, n) == 0)
        {
            pos += n;
            return true;
        }
        return false;
    }

    bool emit(OpCode code, double value = 0.0)
    {
        if (bytecode.count >= AutomationFormulaBytecode::maxOps)
        {
            error = "Formula exceeds maximum instruction count (64).";
            return false;
        }
        bytecode.ops[bytecode.count++] = { code, value };
        return true;
    }

    bool validateStack()
    {
        int depth = 0;
        for (std::size_t i = 0; i < bytecode.count; ++i)
        {
            const auto op = bytecode.ops[i].code;
            switch (op)
            {
                case OpCode::pushConst:
                case OpCode::pushInput:
                    ++depth;
                    break;
                case OpCode::neg:
                case OpCode::abs:
                case OpCode::sin:
                case OpCode::cos:
                case OpCode::tan:
                case OpCode::asin:
                case OpCode::acos:
                case OpCode::atan:
                case OpCode::sqrt:
                case OpCode::exp:
                case OpCode::log:
                case OpCode::log10:
                case OpCode::floor:
                case OpCode::ceil:
                case OpCode::round:
                case OpCode::frac:
                    if (depth < 1) { error = "Invalid formula stack."; return false; }
                    break;
                case OpCode::add:
                case OpCode::sub:
                case OpCode::mul:
                case OpCode::div:
                case OpCode::mod:
                case OpCode::pow:
                case OpCode::tension2:
                case OpCode::min2:
                case OpCode::max2:
                case OpCode::lt:
                case OpCode::le:
                case OpCode::gt:
                case OpCode::ge:
                case OpCode::eq:
                case OpCode::ne:
                    if (depth < 2) { error = "Invalid formula stack."; return false; }
                    --depth;
                    break;
                case OpCode::clamp3:
                case OpCode::select:
                    if (depth < 3) { error = "Invalid formula stack."; return false; }
                    depth -= 2;
                    break;
            }
            if (depth > 64)
            {
                error = "Formula exceeds stack depth.";
                return false;
            }
        }
        if (depth != 1)
        {
            error = "Invalid formula expression.";
            return false;
        }
        return true;
    }

    bool parseComparison(int depth)
    {
        if (!checkDepth(depth) || !parseAdditive(depth))
            return false;
        for (;;)
        {
            if (matchStr("<="))
            {
                if (!parseAdditive(depth) || !emit(OpCode::le)) return false;
            }
            else if (matchStr(">="))
            {
                if (!parseAdditive(depth) || !emit(OpCode::ge)) return false;
            }
            else if (matchStr("=="))
            {
                if (!parseAdditive(depth) || !emit(OpCode::eq)) return false;
            }
            else if (matchStr("!="))
            {
                if (!parseAdditive(depth) || !emit(OpCode::ne)) return false;
            }
            else if (matchStr("<"))
            {
                if (!parseAdditive(depth) || !emit(OpCode::lt)) return false;
            }
            else if (matchStr(">"))
            {
                if (!parseAdditive(depth) || !emit(OpCode::gt)) return false;
            }
            else
                break;
        }
        return true;
    }

    bool parseAdditive(int depth)
    {
        if (!checkDepth(depth) || !parseMultiplicative(depth))
            return false;
        for (;;)
        {
            if (matchStr("+"))
            {
                if (!parseMultiplicative(depth) || !emit(OpCode::add)) return false;
            }
            else if (matchStr("-"))
            {
                if (!parseMultiplicative(depth) || !emit(OpCode::sub)) return false;
            }
            else
                break;
        }
        return true;
    }

    bool parseMultiplicative(int depth)
    {
        if (!checkDepth(depth) || !parseUnary(depth))
            return false;
        for (;;)
        {
            if (matchStr("*"))
            {
                if (!parseUnary(depth) || !emit(OpCode::mul)) return false;
            }
            else if (matchStr("/"))
            {
                if (!parseUnary(depth) || !emit(OpCode::div)) return false;
            }
            else if (matchStr("%"))
            {
                if (!parseUnary(depth) || !emit(OpCode::mod)) return false;
            }
            else
                break;
        }
        return true;
    }

    bool parseUnary(int depth)
    {
        if (!checkDepth(depth))
            return false;
        if (matchStr("+"))
            return parseUnary(depth + 1);
        if (matchStr("-"))
            return parseUnary(depth + 1) && emit(OpCode::neg);
        return parsePower(depth);
    }

    bool parsePower(int depth)
    {
        if (!checkDepth(depth) || !parsePrimary(depth))
            return false;
        if (matchStr("^"))
        {
            if (!parseUnary(depth + 1) || !emit(OpCode::pow))
                return false;
        }
        return true;
    }

    bool parsePrimary(int depth)
    {
        if (!checkDepth(depth))
            return false;
        skipWs();
        if (pos >= len)
        {
            error = "Unexpected end of formula.";
            return false;
        }
        if (matchStr("("))
        {
            if (!parseComparison(depth + 1))
                return false;
            if (!matchStr(")"))
            {
                error = "Missing closing parenthesis.";
                return false;
            }
            return true;
        }
        const char ch = src[pos];
        if (std::isdigit(static_cast<unsigned char>(ch)) || ch == '.')
        {
            char* endPtr = nullptr;
            const double val = std::strtod(src + pos, &endPtr);
            if (endPtr == src + pos || !std::isfinite(val))
            {
                error = "Invalid numeric literal in formula.";
                return false;
            }
            pos = static_cast<std::size_t>(endPtr - src);
            return emit(OpCode::pushConst, val);
        }
        if (std::isalpha(static_cast<unsigned char>(ch)) || ch == '_')
        {
            const std::size_t start = pos;
            while (pos < len && (std::isalnum(static_cast<unsigned char>(src[pos])) || src[pos] == '_'))
                ++pos;
            const juce::String ident = juce::String::fromUTF8(src + start, static_cast<int>(pos - start)).toLowerCase();

            if (!matchStr("("))
            {
                if (ident == "input")
                    return emit(OpCode::pushInput);
                if (ident == "pi")
                    return emit(OpCode::pushConst, std::numbers::pi);
                error = "Unknown identifier: " + ident;
                return false;
            }

            int argCount = 0;
            if (!matchStr(")"))
            {
                for (;;)
                {
                    if (!parseComparison(depth + 1))
                        return false;
                    ++argCount;
                    if (matchStr(","))
                        continue;
                    if (matchStr(")"))
                        break;
                    error = "Expected ',' or ')' in function call: " + ident;
                    return false;
                }
            }

            auto requireArgs = [&](int expected, OpCode code) -> bool
            {
                if (argCount != expected)
                {
                    error = "Function '" + ident + "' expects " + juce::String(expected) + " argument(s).";
                    return false;
                }
                return emit(code);
            };

            if (ident == "sin") return requireArgs(1, OpCode::sin);
            if (ident == "cos") return requireArgs(1, OpCode::cos);
            if (ident == "tan") return requireArgs(1, OpCode::tan);
            if (ident == "asin") return requireArgs(1, OpCode::asin);
            if (ident == "acos") return requireArgs(1, OpCode::acos);
            if (ident == "atan") return requireArgs(1, OpCode::atan);
            if (ident == "abs") return requireArgs(1, OpCode::abs);
            if (ident == "sqrt") return requireArgs(1, OpCode::sqrt);
            if (ident == "exp") return requireArgs(1, OpCode::exp);
            if (ident == "ln" || ident == "log") return requireArgs(1, OpCode::log);
            if (ident == "log10") return requireArgs(1, OpCode::log10);
            if (ident == "floor" || ident == "int") return requireArgs(1, OpCode::floor);
            if (ident == "ceil") return requireArgs(1, OpCode::ceil);
            if (ident == "round") return requireArgs(1, OpCode::round);
            if (ident == "frac") return requireArgs(1, OpCode::frac);
            if (ident == "tension") return requireArgs(2, OpCode::tension2);
            if (ident == "min") return requireArgs(2, OpCode::min2);
            if (ident == "max") return requireArgs(2, OpCode::max2);
            if (ident == "clamp") return requireArgs(3, OpCode::clamp3);
            if (ident == "if") return requireArgs(3, OpCode::select);

            error = "Unknown function: " + ident;
            return false;
        }
        error = "Unexpected token in formula.";
        return false;
    }

    const char* src;
    std::size_t len;
    int charLength {};
    std::size_t pos {};
    AutomationFormulaBytecode& bytecode;
    juce::String& error;
};
} // namespace

double AutomationFormulaBytecode::evaluate(double input) const noexcept
{
    if (!valid || count == 0 || count > maxOps)
        return 0.0;

    std::array<double, 64> stack {};
    std::size_t sp = 0;
    const double cleanInput = sanitizeFinite(input, 0.0);

    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& op = ops[i];
        switch (op.code)
        {
            case OpCode::pushConst:
                if (sp >= stack.size()) return 0.0;
                stack[sp++] = sanitizeFinite(op.value, 0.0);
                break;
            case OpCode::pushInput:
                if (sp >= stack.size()) return 0.0;
                stack[sp++] = cleanInput;
                break;
            case OpCode::neg:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(-stack[sp - 1], 0.0);
                break;
            case OpCode::add:
                if (sp < 2) return 0.0;
                stack[sp - 2] = sanitizeFinite(stack[sp - 2] + stack[sp - 1], 0.0);
                --sp;
                break;
            case OpCode::sub:
                if (sp < 2) return 0.0;
                stack[sp - 2] = sanitizeFinite(stack[sp - 2] - stack[sp - 1], 0.0);
                --sp;
                break;
            case OpCode::mul:
                if (sp < 2) return 0.0;
                stack[sp - 2] = sanitizeFinite(stack[sp - 2] * stack[sp - 1], 0.0);
                --sp;
                break;
            case OpCode::div:
            {
                if (sp < 2) return 0.0;
                const double b = stack[--sp];
                const double a = stack[sp - 1];
                stack[sp - 1] = std::abs(b) > 1.0e-15 ? sanitizeFinite(a / b, 0.0) : 0.0;
                break;
            }
            case OpCode::mod:
            {
                if (sp < 2) return 0.0;
                const double b = stack[--sp];
                const double a = stack[sp - 1];
                stack[sp - 1] = std::abs(b) > 1.0e-15 ? sanitizeFinite(std::fmod(a, b), 0.0) : 0.0;
                break;
            }
            case OpCode::pow:
            {
                if (sp < 2) return 0.0;
                const double b = stack[--sp];
                const double a = stack[sp - 1];
                if ((a == 0.0 && b <= 0.0) || (a < 0.0 && std::floor(b) != b))
                    stack[sp - 1] = 0.0;
                else
                    stack[sp - 1] = sanitizeFinite(std::pow(a, b), 0.0);
                break;
            }
            case OpCode::tension2:
            {
                if (sp < 2) return 0.0;
                const double t = stack[--sp];
                const double x = stack[sp - 1];
                stack[sp - 1] = evalCurveWarp(x, std::clamp(sanitizeFinite(t, 0.0), -1.0, 1.0), CurveType::singleCurve);
                break;
            }
            case OpCode::abs:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::abs(stack[sp - 1]), 0.0);
                break;
            case OpCode::sin:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::sin(stack[sp - 1]), 0.0);
                break;
            case OpCode::cos:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::cos(stack[sp - 1]), 0.0);
                break;
            case OpCode::tan:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::tan(stack[sp - 1]), 0.0);
                break;
            case OpCode::asin:
            {
                if (sp < 1) return 0.0;
                const double x = stack[sp - 1];
                stack[sp - 1] = (x >= -1.0 && x <= 1.0) ? sanitizeFinite(std::asin(x), 0.0) : 0.0;
                break;
            }
            case OpCode::acos:
            {
                if (sp < 1) return 0.0;
                const double x = stack[sp - 1];
                stack[sp - 1] = (x >= -1.0 && x <= 1.0) ? sanitizeFinite(std::acos(x), 0.0) : 0.0;
                break;
            }
            case OpCode::atan:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::atan(stack[sp - 1]), 0.0);
                break;
            case OpCode::sqrt:
            {
                if (sp < 1) return 0.0;
                const double x = stack[sp - 1];
                stack[sp - 1] = x >= 0.0 ? sanitizeFinite(std::sqrt(x), 0.0) : 0.0;
                break;
            }
            case OpCode::exp:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::exp(std::clamp(stack[sp - 1], -700.0, 700.0)), 0.0);
                break;
            case OpCode::log:
            {
                if (sp < 1) return 0.0;
                const double x = stack[sp - 1];
                stack[sp - 1] = x > 0.0 ? sanitizeFinite(std::log(x), 0.0) : 0.0;
                break;
            }
            case OpCode::log10:
            {
                if (sp < 1) return 0.0;
                const double x = stack[sp - 1];
                stack[sp - 1] = x > 0.0 ? sanitizeFinite(std::log10(x), 0.0) : 0.0;
                break;
            }
            case OpCode::floor:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::floor(stack[sp - 1]), 0.0);
                break;
            case OpCode::ceil:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::ceil(stack[sp - 1]), 0.0);
                break;
            case OpCode::round:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(std::round(stack[sp - 1]), 0.0);
                break;
            case OpCode::frac:
                if (sp < 1) return 0.0;
                stack[sp - 1] = sanitizeFinite(stack[sp - 1] - std::floor(stack[sp - 1]), 0.0);
                break;
            case OpCode::min2:
                if (sp < 2) return 0.0;
                stack[sp - 2] = sanitizeFinite(std::min(stack[sp - 2], stack[sp - 1]), 0.0);
                --sp;
                break;
            case OpCode::max2:
                if (sp < 2) return 0.0;
                stack[sp - 2] = sanitizeFinite(std::max(stack[sp - 2], stack[sp - 1]), 0.0);
                --sp;
                break;
            case OpCode::clamp3:
            {
                if (sp < 3) return 0.0;
                double hi = stack[--sp];
                double lo = stack[--sp];
                const double x = stack[sp - 1];
                if (lo > hi)
                    std::swap(lo, hi);
                stack[sp - 1] = sanitizeFinite(std::clamp(x, lo, hi), 0.0);
                break;
            }
            case OpCode::lt:
                if (sp < 2) return 0.0;
                stack[sp - 2] = stack[sp - 2] < stack[sp - 1] ? 1.0 : 0.0;
                --sp;
                break;
            case OpCode::le:
                if (sp < 2) return 0.0;
                stack[sp - 2] = stack[sp - 2] <= stack[sp - 1] ? 1.0 : 0.0;
                --sp;
                break;
            case OpCode::gt:
                if (sp < 2) return 0.0;
                stack[sp - 2] = stack[sp - 2] > stack[sp - 1] ? 1.0 : 0.0;
                --sp;
                break;
            case OpCode::ge:
                if (sp < 2) return 0.0;
                stack[sp - 2] = stack[sp - 2] >= stack[sp - 1] ? 1.0 : 0.0;
                --sp;
                break;
            case OpCode::eq:
                if (sp < 2) return 0.0;
                stack[sp - 2] = std::abs(stack[sp - 2] - stack[sp - 1]) <= 1.0e-12 ? 1.0 : 0.0;
                --sp;
                break;
            case OpCode::ne:
                if (sp < 2) return 0.0;
                stack[sp - 2] = std::abs(stack[sp - 2] - stack[sp - 1]) > 1.0e-12 ? 1.0 : 0.0;
                --sp;
                break;
            case OpCode::select:
            {
                if (sp < 3) return 0.0;
                const double b = stack[--sp];
                const double a = stack[--sp];
                const double cond = stack[sp - 1];
                stack[sp - 1] = (std::abs(cond) > 1.0e-12) ? a : b;
                break;
            }
        }
    }
    return sp == 1 ? sanitizeFinite(stack[0], 0.0) : 0.0;
}

bool compileAutomationFormula(const juce::String& expr, AutomationFormulaBytecode& out, juce::String& error)
{
    FormulaParser parser(expr, out, error);
    return parser.parse();
}

double evalCurveWarp(double t, double tension, CurveType curve) noexcept
{
    const double u = std::clamp(sanitizeFinite(t, 0.0), 0.0, 1.0);
    const double tau = std::clamp(sanitizeFinite(tension, 0.0), -1.0, 1.0);
    double result = u;

    switch (curve)
    {
        case CurveType::singleCurve:
            result = singleCurveWarp(u, tau);
            break;
        case CurveType::doubleCurve:
            result = u < 0.5
                ? 0.5 * singleCurveWarp(2.0 * u, tau)
                : 1.0 - 0.5 * singleCurveWarp(2.0 * (1.0 - u), tau);
            break;
        case CurveType::altSingleCurve:
            result = altSingleCurveWarp(u, tau);
            break;
        case CurveType::altDoubleCurve:
            result = u < 0.5
                ? 0.5 * altSingleCurveWarp(2.0 * u, tau)
                : 1.0 - 0.5 * altSingleCurveWarp(2.0 * (1.0 - u), tau);
            break;
        case CurveType::hold:
            result = u < 1.0 ? 0.0 : 1.0;
            break;
        case CurveType::stairs:
        {
            const long n = std::max<long>(2, std::lround(std::pow(2.0, 1.0 + 4.5 * std::abs(tau))));
            const double nf = static_cast<double>(n);
            result = std::min(1.0, std::floor(u * nf) / (nf - 1.0));
            break;
        }
        case CurveType::smoothStairs:
        {
            const long n = std::max<long>(2, std::lround(std::pow(2.0, 1.0 + 4.5 * std::abs(tau))));
            const double nf = static_cast<double>(n);
            const double scaled = u * nf;
            const double idx = std::floor(scaled);
            const double frac = scaled - idx;
            const double smoothFrac = 0.5 - 0.5 * std::cos(std::numbers::pi * frac);
            result = std::min(1.0, (idx + smoothFrac) / nf);
            break;
        }
        case CurveType::pulse:
        {
            const long c = std::max<long>(1, std::lround(std::pow(2.0, 4.0 * std::abs(tau))));
            result = std::fmod(u * static_cast<double>(c), 1.0) < 0.5 ? 1.0 : 0.0;
            break;
        }
        case CurveType::wave:
        {
            const long c = std::max<long>(1, std::lround(std::pow(2.0, 4.0 * std::abs(tau))));
            result = 0.5 + 0.5 * std::sin(2.0 * std::numbers::pi * static_cast<double>(c) * u);
            break;
        }
        case CurveType::halfSine:
        {
            const long c = std::max<long>(1, std::lround(std::pow(2.0, 4.0 * std::abs(tau))));
            result = std::abs(std::sin(std::numbers::pi * static_cast<double>(c) * u));
            break;
        }
        case CurveType::smooth:
            result = u * u * (3.0 - 2.0 * u);
            break;
    }

    return std::clamp(sanitizeFinite(result, 0.0), 0.0, 1.0);
}

double evaluateRawSpline(std::span<const AutomationNode> nodes, double tick) noexcept
{
    if (nodes.empty())
        return 0.0;
    const double cleanTick = sanitizeFinite(tick, static_cast<double>(nodes.front().tick));
    const auto it = std::upper_bound(nodes.begin(), nodes.end(), cleanTick,
                                     [](double t, const AutomationNode& n) { return t < static_cast<double>(n.tick); });
    if (it == nodes.begin())
        return std::clamp(sanitizeFinite(nodes.front().value, 0.0), 0.0, 1.0);
    if (it == nodes.end())
        return std::clamp(sanitizeFinite(nodes.back().value, 0.0), 0.0, 1.0);

    const auto& n0 = *(it - 1);
    const auto& n1 = *it;
    const double v0 = std::clamp(sanitizeFinite(n0.value, 0.0), 0.0, 1.0);
    const double v1 = std::clamp(sanitizeFinite(n1.value, 0.0), 0.0, 1.0);
    const double dt = static_cast<double>(n1.tick) - static_cast<double>(n0.tick);
    if (dt <= 0.0)
        return v1;

    const double u = std::clamp((cleanTick - static_cast<double>(n0.tick)) / dt, 0.0, 1.0);
    const double w = evalCurveWarp(u, n1.tension, n1.curve);

    double result = 0.0;
    if (n1.curve == CurveType::pulse || n1.curve == CurveType::wave || n1.curve == CurveType::halfSine)
        result = (v0 + (v1 - v0) * u) * w;
    else
        result = v0 + (v1 - v0) * w;

    return std::clamp(sanitizeFinite(result, 0.0), 0.0, 1.0);
}

double evaluateClipLfo(const AutomationLfo& lfo, double localBeats) noexcept
{
    if (!lfo.enabled || !std::isfinite(localBeats))
        return 0.0;

    const double speed = std::max(0.01, sanitizeFinite(lfo.speedBeats, 1.0));
    double phase = localBeats * speed;
    phase -= std::floor(phase);
    if (!std::isfinite(phase))
        return 0.0;

    const double pw = std::clamp(sanitizeFinite(lfo.pulseWidth, 0.5), 0.05, 0.95);
    const double sk = std::clamp(sanitizeFinite(lfo.skew, 0.0), -1.0, 1.0);
    const double midpoint = std::clamp(pw + 0.42 * sk, 0.03, 0.97);
    const double warpedPhase = phase < midpoint
        ? 0.5 * phase / midpoint
        : 0.5 + 0.5 * (phase - midpoint) / (1.0 - midpoint);

    double wave = std::sin(2.0 * std::numbers::pi * warpedPhase);
    const double tens = std::clamp(sanitizeFinite(lfo.tension, 0.0), -1.0, 1.0);
    if (tens != 0.0 && wave != 0.0)
    {
        const double expVal = std::exp2(2.0 * tens);
        wave = std::copysign(std::pow(std::abs(wave), expVal), wave);
    }
    return std::clamp(sanitizeFinite(wave, 0.0), -1.0, 1.0);
}

AutomationEvalResult evaluateAutomationClip(const AutomationClipData& clip, double localTicks) noexcept
{
    return evaluateAutomationClip(clip, localTicks, clip.rootNote);
}

AutomationEvalResult evaluateAutomationClip(const AutomationClipData& clip, double localTicks, int midiNote) noexcept
{
    const double cleanTicks = sanitizeFinite(localTicks, 0.0);
    const double mult = std::clamp(sanitizeFinite(clip.timeMult, 1.0), 0.05, 16.0);
    const double rate = std::exp2(static_cast<double>(midiNote - clip.rootNote) / 12.0) * mult;
    const double scaledTick = cleanTicks * (std::isfinite(rate) && rate > 0.0 ? rate : mult);

    const double raw = evaluateRawSpline(clip.nodes, scaledTick);
    const double localBeats = scaledTick / static_cast<double>(ticksPerBeat);
    const double lfoVal = clip.lfo.enabled ? evaluateClipLfo(clip.lfo, localBeats) : 0.0;
    const double level = std::clamp(sanitizeFinite(clip.lfo.level, 0.0), -1.0, 1.0);

    double combined = raw;
    if (clip.lfo.enabled)
    {
        if (clip.lfo.mode == LfoCombinerMode::multiply)
            combined = raw * (1.0 + lfoVal * level);
        else
            combined = raw + lfoVal * level * 0.5;
    }
    combined = std::clamp(sanitizeFinite(combined, 0.0), 0.0, 1.0);

    const double minR = sanitizeFinite(clip.minRange, 0.0);
    const double maxR = sanitizeFinite(clip.maxRange, 1.0);
    const double scaled = sanitizeFinite(minR + combined * (maxR - minR), minR);
    return { raw, lfoVal, combined, scaled };
}

const char* curveTypeName(CurveType curve) noexcept
{
    switch (curve)
    {
        case CurveType::singleCurve: return "Single Curve";
        case CurveType::doubleCurve: return "Double Curve";
        case CurveType::altSingleCurve: return "Alt Single Curve";
        case CurveType::altDoubleCurve: return "Alt Double Curve";
        case CurveType::hold: return "Hold";
        case CurveType::stairs: return "Stairs";
        case CurveType::smoothStairs: return "Smooth Stairs";
        case CurveType::pulse: return "Pulse";
        case CurveType::wave: return "Wave";
        case CurveType::halfSine: return "Half Sine";
        case CurveType::smooth: return "Smooth";
    }
    return "Single Curve";
}

void flipVertically(AutomationClipData& clip) noexcept
{
    for (auto& node : clip.nodes)
        node.value = std::clamp(1.0 - sanitizeFinite(node.value, 0.5), 0.0, 1.0);
}

void scaleLevels(AutomationClipData& clip, double multiply, double offset, double center) noexcept
{
    if (!std::isfinite(multiply) || !std::isfinite(offset) || !std::isfinite(center))
        return;
    for (auto& node : clip.nodes)
    {
        const double v = sanitizeFinite(node.value, 0.5);
        node.value = std::clamp(center + (v - center) * multiply + offset, 0.0, 1.0);
    }
}

void normalizeLevels(AutomationClipData& clip) noexcept
{
    if (clip.nodes.empty())
        return;
    double minV = 1.0;
    double maxV = 0.0;
    for (const auto& node : clip.nodes)
    {
        const double v = std::clamp(sanitizeFinite(node.value, 0.0), 0.0, 1.0);
        minV = std::min(minV, v);
        maxV = std::max(maxV, v);
    }
    const double span = maxV - minV;
    if (span <= 1.0e-12)
        return;
    for (auto& node : clip.nodes)
    {
        const double v = std::clamp(sanitizeFinite(node.value, 0.0), 0.0, 1.0);
        node.value = std::clamp((v - minV) / span, 0.0, 1.0);
    }
}

void smoothUp(AutomationClipData& clip, double amount, int passes) noexcept
{
    if (clip.nodes.size() < 3)
        return;
    const double a = std::clamp(sanitizeFinite(amount, 0.5), 0.0, 1.0);
    const int numPasses = std::clamp(passes, 1, 64);
    for (int pass = 0; pass < numPasses; ++pass)
    {
        double prev = std::clamp(sanitizeFinite(clip.nodes.front().value, 0.0), 0.0, 1.0);
        for (std::size_t i = 1; i + 1 < clip.nodes.size(); ++i)
        {
            const double cur = std::clamp(sanitizeFinite(clip.nodes[i].value, 0.0), 0.0, 1.0);
            const double next = std::clamp(sanitizeFinite(clip.nodes[i + 1].value, 0.0), 0.0, 1.0);
            const double avg = 0.25 * prev + 0.5 * cur + 0.25 * next;
            clip.nodes[i].value = std::clamp(cur + a * (avg - cur), 0.0, 1.0);
            prev = cur;
        }
    }
}

void decimatePoints(AutomationClipData& clip, double epsilon)
{
    if (clip.nodes.size() <= 2)
        return;
    const double eps = std::max(1.0e-6, sanitizeFinite(epsilon, 0.02));
    std::vector<bool> keep(clip.nodes.size(), false);
    keep.front() = true;
    keep.back() = true;
    rdpDecimate(clip.nodes, 0, clip.nodes.size() - 1, eps, keep);

    std::vector<AutomationNode> filtered;
    filtered.reserve(clip.nodes.size());
    for (std::size_t i = 0; i < clip.nodes.size(); ++i)
        if (keep[i])
            filtered.push_back(clip.nodes[i]);
    clip.nodes = std::move(filtered);
}

void createSequence(AutomationClipData& clip, int stepCount, double highValue, double lowValue,
                    double gateFraction, SequencePreset preset)
{
    const int steps = std::clamp(stepCount, 1, 256);
    const double hi = std::clamp(sanitizeFinite(highValue, 1.0), 0.0, 1.0);
    const double lo = std::clamp(sanitizeFinite(lowValue, 0.0), 0.0, 1.0);
    const double gate = std::clamp(sanitizeFinite(gateFraction, 0.5), 0.05, 0.99);
    const Tick totalTicks = clip.lengthTicks > 0 ? clip.lengthTicks : 4 * ticksPerBar;

    std::vector<AutomationNode> out;
    out.reserve(static_cast<std::size_t>(steps) * 3 + 2);
    auto pushNode = [&out](Tick t, double v, CurveType curve = CurveType::singleCurve)
    {
        if (!out.empty() && t <= out.back().tick)
            t = out.back().tick + 1;
        out.push_back({ t, std::clamp(v, 0.0, 1.0), 0.0, curve });
    };

    for (int s = 0; s < steps; ++s)
    {
        const Tick t0 = static_cast<Tick>(std::llround(static_cast<double>(s) * totalTicks / static_cast<double>(steps)));
        const Tick t1 = static_cast<Tick>(std::llround(static_cast<double>(s + 1) * totalTicks / static_cast<double>(steps)));
        const Tick span = std::max<Tick>(2, t1 - t0);
        const Tick tGate = t0 + std::clamp<Tick>(static_cast<Tick>(std::llround(static_cast<double>(span) * gate)), 1, span - 1);

        switch (preset)
        {
            case SequencePreset::pulse:
            case SequencePreset::gate:
                pushNode(t0, hi, CurveType::hold);
                pushNode(tGate, lo, CurveType::hold);
                break;
            case SequencePreset::sawDown:
                pushNode(t0, hi, CurveType::singleCurve);
                pushNode(tGate, lo, CurveType::hold);
                break;
            case SequencePreset::sawUp:
                pushNode(t0, lo, CurveType::singleCurve);
                pushNode(tGate, hi, CurveType::hold);
                break;
            case SequencePreset::triangle:
            {
                const Tick tMid = t0 + std::max<Tick>(1, (tGate - t0) / 2);
                pushNode(t0, lo, CurveType::singleCurve);
                pushNode(tMid, hi, CurveType::singleCurve);
                if (tGate > tMid)
                    pushNode(tGate, lo, CurveType::hold);
                break;
            }
        }
    }
    pushNode(std::max<Tick>(totalTicks, out.empty() ? totalTicks : out.back().tick + 1), lo, CurveType::hold);
    if (out.size() > static_cast<std::size_t>(maxAutomationNodes))
        out.resize(static_cast<std::size_t>(maxAutomationNodes));
    clip.nodes = std::move(out);
}

void createSequence(AutomationClipData& clip, std::span<const double> stepLevels, double gateFraction)
{
    if (stepLevels.empty())
        return;
    const int steps = std::min(static_cast<int>(stepLevels.size()), 256);
    const double gate = std::clamp(sanitizeFinite(gateFraction, 0.5), 0.05, 1.0);
    const Tick totalTicks = clip.lengthTicks > 0 ? clip.lengthTicks : 4 * ticksPerBar;

    std::vector<AutomationNode> out;
    out.reserve(static_cast<std::size_t>(steps) * 2 + 2);
    auto pushNode = [&out](Tick t, double v)
    {
        if (!out.empty() && t <= out.back().tick)
            t = out.back().tick + 1;
        out.push_back({ t, std::clamp(sanitizeFinite(v, 0.0), 0.0, 1.0), 0.0, CurveType::hold });
    };

    for (int s = 0; s < steps; ++s)
    {
        const Tick t0 = static_cast<Tick>(std::llround(static_cast<double>(s) * totalTicks / static_cast<double>(steps)));
        const Tick t1 = static_cast<Tick>(std::llround(static_cast<double>(s + 1) * totalTicks / static_cast<double>(steps)));
        const double lvl = std::clamp(sanitizeFinite(stepLevels[static_cast<std::size_t>(s)], 0.0), 0.0, 1.0);
        pushNode(t0, lvl);
        if (gate < 0.999 && t1 - t0 >= 2)
        {
            const Tick tGate = t0 + std::clamp<Tick>(static_cast<Tick>(std::llround(static_cast<double>(t1 - t0) * gate)), 1, t1 - t0 - 1);
            pushNode(tGate, 0.0);
        }
    }
    pushNode(std::max<Tick>(totalTicks, out.empty() ? totalTicks : out.back().tick + 1), 0.0);
    if (out.size() > static_cast<std::size_t>(maxAutomationNodes))
        out.resize(static_cast<std::size_t>(maxAutomationNodes));
    clip.nodes = std::move(out);
}

std::vector<AutomationNode> analyzeAudioToEnvelope(const Sample& sample, double bpm, double windowMs, double decimateEpsilon)
{
    const int numChannels = sample.audio.getNumChannels();
    const int numSamples = sample.audio.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0 || !std::isfinite(sample.sampleRate) || sample.sampleRate <= 0.0
        || !std::isfinite(bpm) || bpm <= 0.0)
        return {};

    const double clampedWinMs = std::clamp(sanitizeFinite(windowMs, 20.0), 1.0, 1000.0);
    const int winSamples = std::max(1, static_cast<int>(std::lround(clampedWinMs * 0.001 * sample.sampleRate)));
    std::vector<AutomationNode> nodes;
    nodes.reserve(static_cast<std::size_t>(numSamples / winSamples) + 2);

    double maxPeak = 0.0;
    for (int start = 0; start < numSamples; start += winSamples)
    {
        const int end = std::min(numSamples, start + winSamples);
        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float* ptr = sample.audio.getReadPointer(ch);
            for (int i = start; i < end; ++i)
            {
                const float s = ptr[i];
                if (std::isfinite(s))
                    peak = std::max(peak, std::abs(s));
            }
        }
        const double beats = (static_cast<double>(start) / sample.sampleRate) * (bpm / 60.0);
        const Tick tick = std::max<Tick>(0, toTicks(beats));
        if (!nodes.empty() && tick <= nodes.back().tick)
            continue;
        const double val = static_cast<double>(peak);
        maxPeak = std::max(maxPeak, val);
        nodes.push_back({ tick, val, 0.0, CurveType::singleCurve });
    }

    if (nodes.empty())
        return {};

    if (maxPeak > 1.0e-9)
    {
        for (auto& n : nodes)
            n.value = std::clamp(n.value / maxPeak, 0.0, 1.0);
    }

    AutomationClipData temp;
    temp.nodes = std::move(nodes);
    double eps = std::max(1.0e-4, sanitizeFinite(decimateEpsilon, 0.02));
    decimatePoints(temp, eps);
    while (temp.nodes.size() > static_cast<std::size_t>(maxAutomationNodes))
    {
        eps *= 1.5;
        decimatePoints(temp, eps);
    }
    return std::move(temp.nodes);
}

juce::var encodeAutomationClipData(const AutomationClipData& clip)
{
    auto* root = new juce::DynamicObject();
    root->setProperty("minRange", clip.minRange);
    root->setProperty("maxRange", clip.maxRange);
    root->setProperty("timeMult", clip.timeMult);
    root->setProperty("rootNote", clip.rootNote);
    root->setProperty("lengthTicks", clip.lengthTicks);
    root->setProperty("loopStartTick", clip.loopStartTick);
    root->setProperty("loopEndTick", clip.loopEndTick);
    root->setProperty("colourArgb", static_cast<juce::int64>(clip.colourArgb));

    auto* lfoObj = new juce::DynamicObject();
    lfoObj->setProperty("enabled", clip.lfo.enabled);
    lfoObj->setProperty("mode", static_cast<int>(clip.lfo.mode));
    lfoObj->setProperty("speedBeats", clip.lfo.speedBeats);
    lfoObj->setProperty("tension", clip.lfo.tension);
    lfoObj->setProperty("skew", clip.lfo.skew);
    lfoObj->setProperty("pulseWidth", clip.lfo.pulseWidth);
    lfoObj->setProperty("level", clip.lfo.level);
    root->setProperty("lfo", juce::var(lfoObj));

    juce::Array<juce::var> nodesArr;
    for (const auto& node : clip.nodes)
    {
        auto* nObj = new juce::DynamicObject();
        nObj->setProperty("tick", node.tick);
        nObj->setProperty("value", node.value);
        nObj->setProperty("tension", node.tension);
        nObj->setProperty("curve", static_cast<int>(node.curve));
        nodesArr.add(juce::var(nObj));
    }
    root->setProperty("nodes", nodesArr);

    juce::Array<juce::var> targetsArr;
    for (const auto& link : clip.targets)
    {
        auto* tObj = new juce::DynamicObject();
        tObj->setProperty("target", encodeTarget(link.target));
        tObj->setProperty("formula", link.formula);
        tObj->setProperty("smoothingMs", static_cast<double>(link.smoothingMs));
        targetsArr.add(juce::var(tObj));
    }
    root->setProperty("targets", targetsArr);

    return juce::var(root);
}

bool decodeAutomationClipData(const juce::var& data, AutomationClipData& out)
{
    if (!data.isObject())
        return false;

    AutomationClipData parsed;
    if (!readFiniteDouble(data.getProperty("minRange", 0.0), -1.0e6, 1.0e6, parsed.minRange)
        || !readFiniteDouble(data.getProperty("maxRange", 1.0), -1.0e6, 1.0e6, parsed.maxRange)
        || !readFiniteDouble(data.getProperty("timeMult", 1.0), 0.05, 16.0, parsed.timeMult)
        || !readIntRange(data.getProperty("rootNote", 60), 0, 127, parsed.rootNote)
        || !readIntRange(data.getProperty("lengthTicks", 4 * ticksPerBar), 1, timelineLimit, parsed.lengthTicks)
        || !readIntRange(data.getProperty("loopStartTick", -1), -1, timelineLimit, parsed.loopStartTick)
        || !readIntRange(data.getProperty("loopEndTick", -1), -1, timelineLimit, parsed.loopEndTick))
        return false;

    if ((parsed.loopStartTick >= 0) != (parsed.loopEndTick >= 0))
        return false;
    if (parsed.loopStartTick >= 0 && parsed.loopEndTick >= 0 && parsed.loopStartTick >= parsed.loopEndTick)
        return false;
    if ((parsed.loopStartTick >= 0 && parsed.loopStartTick > parsed.lengthTicks)
        || (parsed.loopEndTick >= 0 && parsed.loopEndTick > parsed.lengthTicks))
        return false;

    const auto colourVar = data.getProperty("colourArgb", static_cast<juce::int64>(0xffff9c2au));
    if (colourVar.isDouble())
    {
        const double d = static_cast<double>(colourVar);
        if (!std::isfinite(d) || d < 0.0 || d > static_cast<double>(0xffffffffu) || d != std::floor(d))
            return false;
        parsed.colourArgb = static_cast<std::uint32_t>(static_cast<juce::int64>(d));
    }
    else if (colourVar.isInt() || colourVar.isInt64())
    {
        const juce::int64 raw = static_cast<juce::int64>(colourVar);
        if (raw < 0 || raw > static_cast<juce::int64>(0xffffffffu))
            return false;
        parsed.colourArgb = static_cast<std::uint32_t>(raw);
    }
    else
    {
        return false;
    }

    if (data.hasProperty("lfo"))
    {
        const auto lfoVar = data.getProperty("lfo", {});
        if (!lfoVar.isObject())
            return false;
        const auto enabledVar = lfoVar.getProperty("enabled", false);
        if (!enabledVar.isBool())
            return false;
        int modeInt {};
        if (!readIntRange(lfoVar.getProperty("mode", 0), 0, 1, modeInt)
            || !readFiniteDouble(lfoVar.getProperty("speedBeats", 1.0), 0.01, 256.0, parsed.lfo.speedBeats)
            || !readFiniteDouble(lfoVar.getProperty("tension", 0.0), -1.0, 1.0, parsed.lfo.tension)
            || !readFiniteDouble(lfoVar.getProperty("skew", 0.0), -1.0, 1.0, parsed.lfo.skew)
            || !readFiniteDouble(lfoVar.getProperty("pulseWidth", 0.5), 0.05, 0.95, parsed.lfo.pulseWidth)
            || !readFiniteDouble(lfoVar.getProperty("level", 0.4), -1.0, 1.0, parsed.lfo.level))
            return false;
        parsed.lfo.enabled = static_cast<bool>(enabledVar);
        parsed.lfo.mode = static_cast<LfoCombinerMode>(modeInt);
    }

    const auto nodesVar = data.getProperty("nodes", juce::Array<juce::var> {});
    if (!nodesVar.isArray() || nodesVar.size() > maxAutomationNodes)
        return false;
    parsed.nodes.reserve(static_cast<std::size_t>(nodesVar.size()));
    for (const auto& item : *nodesVar.getArray())
    {
        if (!item.isObject())
            return false;
        AutomationNode node;
        int curveInt {};
        if (!readIntRange(item.getProperty("tick", {}), 0, timelineLimit, node.tick)
            || !readFiniteDouble(item.getProperty("value", {}), 0.0, 1.0, node.value)
            || !readFiniteDouble(item.getProperty("tension", 0.0), -1.0, 1.0, node.tension)
            || !readIntRange(item.getProperty("curve", 0), 0, static_cast<int>(CurveType::smooth), curveInt))
            return false;
        if (!parsed.nodes.empty() && node.tick < parsed.nodes.back().tick)
            return false;
        node.curve = static_cast<CurveType>(curveInt);
        parsed.nodes.push_back(node);
    }

    const auto targetsVar = data.getProperty("targets", juce::Array<juce::var> {});
    if (!targetsVar.isArray() || targetsVar.size() > maxAutomationTargets)
        return false;
    parsed.targets.reserve(static_cast<std::size_t>(targetsVar.size()));
    for (const auto& item : *targetsVar.getArray())
    {
        if (!item.isObject())
            return false;
        AutomationTargetLink link;
        if (!decodeTarget(item.getProperty("target", {}), link.target))
            return false;
        link.formula = item.getProperty("formula", "Input").toString().substring(0, 256);
        if (link.formula.isEmpty())
            link.formula = "Input";
        double sm {};
        if (!readFiniteDouble(item.getProperty("smoothingMs", 10.0), 0.0, 5000.0, sm))
            return false;
        link.smoothingMs = static_cast<float>(sm);
        parsed.targets.push_back(std::move(link));
    }

    out = std::move(parsed);
    return true;
}

juce::String encodeAutomationStateJson(const AutomationClipData& clip)
{
    return juce::JSON::toString(encodeAutomationClipData(clip));
}

bool decodeAutomationStateJson(const juce::String& json, AutomationClipData& out)
{
    const auto parsed = juce::JSON::parse(json);
    return decodeAutomationClipData(parsed, out);
}

double normalizedToNative(const AutomatableParamDescriptor& desc, double normalized) noexcept
{
    const double n = std::clamp(sanitizeFinite(normalized, 0.0), 0.0, 1.0);
    if (desc.maxValue <= desc.minValue)
        return desc.minValue;

    if (desc.discrete)
    {
        const double raw = desc.minValue + n * (desc.maxValue - desc.minValue);
        return std::clamp(std::round(raw), desc.minValue, desc.maxValue);
    }

    if (desc.logarithmic && desc.minValue > 0.0 && desc.maxValue > desc.minValue)
    {
        const double ratio = desc.maxValue / desc.minValue;
        const double native = desc.minValue * std::pow(ratio, n);
        return std::clamp(sanitizeFinite(native, desc.minValue), desc.minValue, desc.maxValue);
    }

    const double native = desc.minValue + n * (desc.maxValue - desc.minValue);
    return std::clamp(sanitizeFinite(native, desc.minValue), desc.minValue, desc.maxValue);
}

double nativeToNormalized(const AutomatableParamDescriptor& desc, double native) noexcept
{
    if (desc.maxValue <= desc.minValue)
        return 0.0;
    const double clamped = std::clamp(sanitizeFinite(native, desc.minValue), desc.minValue, desc.maxValue);

    if (desc.logarithmic && desc.minValue > 0.0 && desc.maxValue > desc.minValue)
    {
        const double ratio = desc.maxValue / desc.minValue;
        const double logDenom = std::log(ratio);
        if (std::abs(logDenom) <= 1.0e-12)
            return 0.0;
        return std::clamp(sanitizeFinite(std::log(clamped / desc.minValue) / logDenom, 0.0), 0.0, 1.0);
    }

    return std::clamp(sanitizeFinite((clamped - desc.minValue) / (desc.maxValue - desc.minValue), 0.0), 0.0, 1.0);
}

juce::String formatAutomationValue(const AutomatableParamDescriptor& desc, double normalized)
{
    const double native = normalizedToNative(desc, normalized);
    if (desc.choices.isNotEmpty())
    {
        const auto tokens = juce::StringArray::fromTokens(desc.choices, "|", "");
        const int idx = static_cast<int>(std::lround(native - desc.minValue));
        if (juce::isPositiveAndBelow(idx, tokens.size()))
            return tokens[idx];
    }
    if (desc.discrete)
        return juce::String(static_cast<int>(std::lround(native))) + desc.unit;

    const int decimals = desc.step >= 1.0 ? 0 : (desc.step >= 0.09 ? 1 : 2);
    return juce::String(native, decimals) + desc.unit;
}

std::vector<AutomatableParamDescriptor> listProjectAutomatableTargets(const Project& project)
{
    std::vector<AutomatableParamDescriptor> list;
    using namespace AutomationParam;

    for (const auto& ch : project.channels)
    {
        if (ch.isAutomation())
            continue;
        const juce::String chCat = "Channel: " + ch.name;
        list.push_back(makeDescriptor({ AutomationDomain::channel, ch.id, -1, chGain, -1 }, chCat, "Volume", "",
                                      0.0, 1.25, ch.mix.gain, 0.01));
        list.push_back(makeDescriptor({ AutomationDomain::channel, ch.id, -1, chPan, -1 }, chCat, "Pan", "",
                                      -1.0, 1.0, ch.mix.pan, 0.01));
        list.push_back(makeDescriptor({ AutomationDomain::channel, ch.id, -1, chMute, -1 }, chCat, "Mute", "",
                                      0.0, 1.0, ch.mix.muted ? 1.0 : 0.0, 1.0, false, true, "Active|Muted"));

        if (ch.instrument.kind == ProcessorKind::none)
        {
            const juce::String smpCat = "Sampler: " + ch.name;
            list.push_back(makeDescriptor({ AutomationDomain::sampler, ch.id, -1, smpPitch, -1 }, smpCat, "Pitch", "",
                                          -1.0, 1.0, ch.sampler.pitchKnob, 0.01));
            list.push_back(makeDescriptor({ AutomationDomain::sampler, ch.id, -1, smpStartOffset, -1 }, smpCat, "Sample start", "",
                                          0.0, 0.999, ch.sampler.startOffset, 0.001));
            list.push_back(makeDescriptor({ AutomationDomain::sampler, ch.id, -1, smpFilterCutoff, -1 }, smpCat, "Filter cutoff", "",
                                          0.0, 1.0, ch.sampler.instrument.filterCutoff, 0.001));
            list.push_back(makeDescriptor({ AutomationDomain::sampler, ch.id, -1, smpFilterResonance, -1 }, smpCat, "Filter resonance", "",
                                          0.0, 1.0, ch.sampler.instrument.filterResonance, 0.001));
            list.push_back(makeDescriptor({ AutomationDomain::sampler, ch.id, -1, smpStretchMul, -1 }, smpCat, "Stretch multiplier", "x",
                                          0.25, 4.0, ch.sampler.stretchMul, 0.01, true));
            list.push_back(makeDescriptor({ AutomationDomain::sampler, ch.id, -1, smpStretchPitchCents, -1 }, smpCat, "Stretch pitch", " ct",
                                          -1200.0, 1200.0, ch.sampler.stretchPitchCents, 1.0));
        }
        else if (ch.instrument.kind == ProcessorKind::hexion && ch.instrument.hexionPatch)
        {
            const auto& patch = *ch.instrument.hexionPatch;
            const juce::String hxCat = "Hexion: " + ch.name;
            list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxVolume, -1 }, hxCat, "Volume", "",
                                          0.0, 1.0, 1.0, 0.01));
            list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxPan, -1 }, hxCat, "Pan", "",
                                          -1.0, 1.0, 0.0, 0.01));
            list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxGlobalPitch, -1 }, hxCat, "Global pitch", " st",
                                          -24.0, 24.0, 0.0, 0.1));
            {
                const auto& cx = hexion::mainControls[hexion::main::x];
                const auto& cy = hexion::mainControls[hexion::main::y];
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxX, -1 }, hxCat, cx.name, cx.unit,
                                              cx.min, cx.max, patch.global[hexion::main::x], cx.step));
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxY, -1 }, hxCat, cy.name, cy.unit,
                                              cy.min, cy.max, patch.global[hexion::main::y], cy.step));
            }
            for (int f = 0; f < hexion::filters; ++f)
            {
                const juce::String fPrefix = "Filter " + juce::String(f + 1) + " ";
                const auto& cCut = hexion::filterControls[hexion::filt::cut];
                const auto& cRes = hexion::filterControls[hexion::filt::res];
                const auto& cDrv = hexion::filterControls[hexion::filt::drive];
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxFiltCut, f }, hxCat, fPrefix + cCut.name, cCut.unit,
                                              cCut.min, cCut.max, patch.filter[static_cast<std::size_t>(f)].values[hexion::filt::cut], cCut.step, true));
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxFiltRes, f }, hxCat, fPrefix + cRes.name, cRes.unit,
                                              cRes.min, cRes.max, patch.filter[static_cast<std::size_t>(f)].values[hexion::filt::res], cRes.step));
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxFiltDrive, f }, hxCat, fPrefix + cDrv.name, cDrv.unit,
                                              cDrv.min, cDrv.max, patch.filter[static_cast<std::size_t>(f)].values[hexion::filt::drive], cDrv.step));
            }
            {
                const auto& cWet = hexion::chorusControls[hexion::chorus::wet];
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxChorusWet, 3 }, hxCat,
                                              juce::String("Chorus ") + cWet.name, cWet.unit,
                                              cWet.min, cWet.max, patch.chorus[hexion::chorus::wet], cWet.step));
            }
            for (int d = 0; d < 3; ++d)
            {
                const juce::String dPrefix = "Delay " + juce::String(d + 1) + " ";
                const auto& cWet = hexion::delayControls[hexion::delay::wet];
                const auto& cFb = hexion::delayControls[hexion::delay::feedback];
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxDelayWet, 4 + d }, hxCat, dPrefix + cWet.name, cWet.unit,
                                              cWet.min, cWet.max, patch.delay[static_cast<std::size_t>(d)][hexion::delay::wet], cWet.step));
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxDelayFeedback, 4 + d }, hxCat, dPrefix + cFb.name, cFb.unit,
                                              cFb.min, cFb.max, patch.delay[static_cast<std::size_t>(d)][hexion::delay::feedback], cFb.step));
            }
            {
                const auto& cWet = hexion::roomControls[hexion::room::wet];
                list.push_back(makeDescriptor({ AutomationDomain::hexion, ch.id, -1, hxRoomWet, 7 }, hxCat,
                                              juce::String("Reverb ") + cWet.name, cWet.unit,
                                              cWet.min, cWet.max, patch.room[hexion::room::wet], cWet.step));
            }
        }
        else if (ch.instrument.kind == ProcessorKind::vst3 && ch.instrument.runtime && ch.instrument.runtime->plugin())
        {
            const juce::String vstCat = "VST3: " + ch.name;
            const auto& params = ch.instrument.runtime->plugin()->getParameters();
            for (int pIdx = 0; pIdx < params.size(); ++pIdx)
            {
                if (auto* p = params[pIdx])
                    list.push_back(makeDescriptor({ AutomationDomain::vst3Instrument, ch.id, -1, pIdx, -1 },
                                                  vstCat, p->getName(64), "", 0.0, 1.0, p->getValue(), 0.001));
            }
        }
    }

    for (int busIdx = 0; busIdx < static_cast<int>(project.buses.size()); ++busIdx)
    {
        const auto& bus = project.buses[static_cast<std::size_t>(busIdx)];
        const juce::String busName = busIdx == 0 ? "Master" : ("Insert " + juce::String(busIdx));
        const juce::String busCat = "Mixer: " + busName;
        list.push_back(makeDescriptor({ AutomationDomain::bus, busIdx, -1, busGain, -1 }, busCat, "Volume", "",
                                      0.0, static_cast<double>(maxBusGain), bus.gain, 0.01));
        list.push_back(makeDescriptor({ AutomationDomain::bus, busIdx, -1, busPan, -1 }, busCat, "Pan", "",
                                      -1.0, 1.0, bus.pan, 0.01));
        list.push_back(makeDescriptor({ AutomationDomain::bus, busIdx, -1, busMute, -1 }, busCat, "Mute", "",
                                      0.0, 1.0, bus.muted ? 1.0 : 0.0, 1.0, false, true, "Active|Muted"));
        list.push_back(makeDescriptor({ AutomationDomain::bus, busIdx, -1, busStereoWidth, -1 }, busCat, "Stereo width", "",
                                      0.0, 2.0, bus.stereoWidth, 0.01));

        for (const auto& send : bus.sends)
        {
            if (send.sidechain)
                continue;
            const juce::String dstName = send.destination == 0 ? "Master" : ("Insert " + juce::String(send.destination));
            list.push_back(makeDescriptor({ AutomationDomain::bus, busIdx, -1, busSendGain, send.destination },
                                          busCat, "Send to " + dstName, "", 0.0, 1.25, send.gain, 0.01));
        }

        const auto eqSpecs = effectParameters(ProcessorKind::equalizer);
        const auto eqVals = bus.trackEQ ? *bus.trackEQ : defaultEffectParameters(ProcessorKind::equalizer);
        for (int i = 0; i < static_cast<int>(eqSpecs.size()); ++i)
        {
            list.push_back(effectParamDescriptor({ AutomationDomain::bus, busIdx, -1, busEqBase + i, -1 },
                                                 busCat + " EQ", ProcessorKind::equalizer, i,
                                                 eqVals[static_cast<std::size_t>(i)]));
        }

        for (int slotIdx = 0; slotIdx < static_cast<int>(bus.effects.size()); ++slotIdx)
        {
            const auto& slot = bus.effects[static_cast<std::size_t>(slotIdx)];
            const juce::String fxCat = busName + " FX " + juce::String(slotIdx + 1) + ": " + slot.name;
            list.push_back(makeDescriptor({ AutomationDomain::busEffect, busIdx, slotIdx, fxMix, -1 },
                                          fxCat, "Mix", "", 0.0, 1.0, slot.mix, 0.01));
            list.push_back(makeDescriptor({ AutomationDomain::busEffect, busIdx, slotIdx, fxBypass, -1 },
                                          fxCat, "Bypass", "", 0.0, 1.0, slot.bypass ? 1.0 : 0.0, 1.0, false, true, "Active|Bypassed"));
            list.push_back(makeDescriptor({ AutomationDomain::busEffect, busIdx, slotIdx, fxAmount, -1 },
                                          fxCat, "Amount", "", 0.0, 1.0, slot.amount, 0.01));

            if (slot.kind == ProcessorKind::vst3)
            {
                if (slot.runtime && slot.runtime->plugin())
                {
                    const auto& params = slot.runtime->plugin()->getParameters();
                    for (int pIdx = 0; pIdx < params.size(); ++pIdx)
                    {
                        if (auto* p = params[pIdx])
                            list.push_back(makeDescriptor({ AutomationDomain::vst3Effect, busIdx, slotIdx, pIdx, -1 },
                                                          fxCat, p->getName(64), "", 0.0, 1.0, p->getValue(), 0.001));
                    }
                }
            }
            else
            {
                const auto fxSpecs = effectParameters(slot.kind);
                const auto fxVals = slot.parameters ? *slot.parameters : defaultEffectParameters(slot.kind, slot.amount);
                for (int i = 0; i < static_cast<int>(fxSpecs.size()); ++i)
                {
                    list.push_back(effectParamDescriptor({ AutomationDomain::busEffect, busIdx, slotIdx, fxParamBase + i, -1 },
                                                         fxCat, slot.kind, i, fxVals[static_cast<std::size_t>(i)]));
                }
            }
        }
    }

    for (const auto& clip : project.clips)
    {
        if (!clip.isAudio())
            continue;
        const auto* asset = project.findAsset(clip.assetId);
        const auto* linked = asset != nullptr ? project.findSamplerForAsset(*asset) : nullptr;
        const float defGain = linked != nullptr ? linked->mix.gain : 1.0f;
        const float defPan = linked != nullptr ? linked->mix.pan : 0.0f;
        const juce::String acName = asset != nullptr ? asset->file.getFileName() : ("Audio Clip " + juce::String(clip.id));
        const juce::String acCat = "Audio Clip: " + acName;
        list.push_back(makeDescriptor({ AutomationDomain::audioClip, clip.id, -1, acVolume, -1 },
                                      acCat, "Volume", "", 0.0, 1.25, defGain, 0.01));
        list.push_back(makeDescriptor({ AutomationDomain::audioClip, clip.id, -1, acPan, -1 },
                                      acCat, "Pan", "", -1.0, 1.0, defPan, 0.01));
    }

    list.push_back(makeDescriptor({ AutomationDomain::transportBpm, 0, -1, trBpm, -1 },
                                  "Transport", "Tempo", " BPM", 20.0, 999.0, project.bpm, 0.1));

    return list;
}

std::optional<AutomatableParamDescriptor> describeAutomationTarget(const Project& project, const AutomationTarget& target)
{
    using namespace AutomationParam;

    switch (target.domain)
    {
        case AutomationDomain::channel:
        {
            const auto* ch = project.findChannel(target.objectId);
            if (ch == nullptr)
                return std::nullopt;
            const juce::String cat = "Channel: " + ch->name;
            if (target.paramIndex == chGain)
                return makeDescriptor(target, cat, "Volume", "", 0.0, 1.25, ch->mix.gain, 0.01);
            if (target.paramIndex == chPan)
                return makeDescriptor(target, cat, "Pan", "", -1.0, 1.0, ch->mix.pan, 0.01);
            if (target.paramIndex == chMute)
                return makeDescriptor(target, cat, "Mute", "", 0.0, 1.0, ch->mix.muted ? 1.0 : 0.0, 1.0, false, true, "Active|Muted");
            return std::nullopt;
        }
        case AutomationDomain::sampler:
        {
            const auto* ch = project.findChannel(target.objectId);
            if (ch == nullptr || ch->instrument.kind != ProcessorKind::none)
                return std::nullopt;
            const juce::String cat = "Sampler: " + ch->name;
            switch (target.paramIndex)
            {
                case smpPitch: return makeDescriptor(target, cat, "Pitch", "", -1.0, 1.0, ch->sampler.pitchKnob, 0.01);
                case smpStartOffset: return makeDescriptor(target, cat, "Sample start", "", 0.0, 0.999, ch->sampler.startOffset, 0.001);
                case smpFilterCutoff: return makeDescriptor(target, cat, "Filter cutoff", "", 0.0, 1.0, ch->sampler.instrument.filterCutoff, 0.001);
                case smpFilterResonance: return makeDescriptor(target, cat, "Filter resonance", "", 0.0, 1.0, ch->sampler.instrument.filterResonance, 0.001);
                case smpStretchMul: return makeDescriptor(target, cat, "Stretch multiplier", "x", 0.25, 4.0, ch->sampler.stretchMul, 0.01, true);
                case smpStretchPitchCents: return makeDescriptor(target, cat, "Stretch pitch", " ct", -1200.0, 1200.0, ch->sampler.stretchPitchCents, 1.0);
                default: return std::nullopt;
            }
        }
        case AutomationDomain::hexion:
        {
            const auto* ch = project.findChannel(target.objectId);
            if (ch == nullptr || ch->instrument.kind != ProcessorKind::hexion || !ch->instrument.hexionPatch)
                return std::nullopt;
            const auto& patch = *ch->instrument.hexionPatch;
            const juce::String cat = "Hexion: " + ch->name;
            if (target.auxIndex == -1)
            {
                switch (target.paramIndex)
                {
                    case hxVolume: return makeDescriptor(target, cat, "Volume", "", 0.0, 1.0, 1.0, 0.01);
                    case hxPan: return makeDescriptor(target, cat, "Pan", "", -1.0, 1.0, 0.0, 0.01);
                    case hxGlobalPitch: return makeDescriptor(target, cat, "Global pitch", " st", -24.0, 24.0, 0.0, 0.1);
                    case hxX:
                    {
                        const auto& c = hexion::mainControls[hexion::main::x];
                        return makeDescriptor(target, cat, c.name, c.unit, c.min, c.max, patch.global[hexion::main::x], c.step);
                    }
                    case hxY:
                    {
                        const auto& c = hexion::mainControls[hexion::main::y];
                        return makeDescriptor(target, cat, c.name, c.unit, c.min, c.max, patch.global[hexion::main::y], c.step);
                    }
                    default: return std::nullopt;
                }
            }
            if (target.auxIndex >= 0 && target.auxIndex < hexion::filters)
            {
                const juce::String fPrefix = "Filter " + juce::String(target.auxIndex + 1) + " ";
                const auto& f = patch.filter[static_cast<std::size_t>(target.auxIndex)].values;
                if (target.paramIndex == hxFiltCut)
                {
                    const auto& c = hexion::filterControls[hexion::filt::cut];
                    return makeDescriptor(target, cat, fPrefix + c.name, c.unit, c.min, c.max, f[hexion::filt::cut], c.step, true);
                }
                if (target.paramIndex == hxFiltRes)
                {
                    const auto& c = hexion::filterControls[hexion::filt::res];
                    return makeDescriptor(target, cat, fPrefix + c.name, c.unit, c.min, c.max, f[hexion::filt::res], c.step);
                }
                if (target.paramIndex == hxFiltDrive)
                {
                    const auto& c = hexion::filterControls[hexion::filt::drive];
                    return makeDescriptor(target, cat, fPrefix + c.name, c.unit, c.min, c.max, f[hexion::filt::drive], c.step);
                }
                return std::nullopt;
            }
            if (target.auxIndex == 3 && target.paramIndex == hxChorusWet)
            {
                const auto& c = hexion::chorusControls[hexion::chorus::wet];
                return makeDescriptor(target, cat, juce::String("Chorus ") + c.name, c.unit,
                                      c.min, c.max, patch.chorus[hexion::chorus::wet], c.step);
            }
            if (target.auxIndex >= 4 && target.auxIndex <= 6)
            {
                const int d = target.auxIndex - 4;
                const juce::String dPrefix = "Delay " + juce::String(d + 1) + " ";
                if (target.paramIndex == hxDelayWet)
                {
                    const auto& c = hexion::delayControls[hexion::delay::wet];
                    return makeDescriptor(target, cat, dPrefix + c.name, c.unit, c.min, c.max,
                                          patch.delay[static_cast<std::size_t>(d)][hexion::delay::wet], c.step);
                }
                if (target.paramIndex == hxDelayFeedback)
                {
                    const auto& c = hexion::delayControls[hexion::delay::feedback];
                    return makeDescriptor(target, cat, dPrefix + c.name, c.unit, c.min, c.max,
                                          patch.delay[static_cast<std::size_t>(d)][hexion::delay::feedback], c.step);
                }
                return std::nullopt;
            }
            if (target.auxIndex == 7 && target.paramIndex == hxRoomWet)
            {
                const auto& c = hexion::roomControls[hexion::room::wet];
                return makeDescriptor(target, cat, juce::String("Reverb ") + c.name, c.unit,
                                      c.min, c.max, patch.room[hexion::room::wet], c.step);
            }
            return std::nullopt;
        }
        case AutomationDomain::bus:
        {
            if (!juce::isPositiveAndBelow(target.objectId, static_cast<int>(project.buses.size())))
                return std::nullopt;
            const auto& bus = project.buses[static_cast<std::size_t>(target.objectId)];
            const juce::String busName = target.objectId == 0 ? "Master" : ("Insert " + juce::String(target.objectId));
            const juce::String busCat = "Mixer: " + busName;
            if (target.paramIndex == busGain)
                return makeDescriptor(target, busCat, "Volume", "", 0.0, static_cast<double>(maxBusGain), bus.gain, 0.01);
            if (target.paramIndex == busPan)
                return makeDescriptor(target, busCat, "Pan", "", -1.0, 1.0, bus.pan, 0.01);
            if (target.paramIndex == busMute)
                return makeDescriptor(target, busCat, "Mute", "", 0.0, 1.0, bus.muted ? 1.0 : 0.0, 1.0, false, true, "Active|Muted");
            if (target.paramIndex == busStereoWidth)
                return makeDescriptor(target, busCat, "Stereo width", "", 0.0, 2.0, bus.stereoWidth, 0.01);
            if (target.paramIndex == busSendGain)
            {
                const auto found = std::find_if(bus.sends.begin(), bus.sends.end(), [&target](const Send& s)
                {
                    return !s.sidechain && s.destination == target.auxIndex;
                });
                if (found == bus.sends.end())
                    return std::nullopt;
                const juce::String dstName = found->destination == 0 ? "Master" : ("Insert " + juce::String(found->destination));
                return makeDescriptor(target, busCat, "Send to " + dstName, "", 0.0, 1.25, found->gain, 0.01);
            }
            if (target.paramIndex >= busEqBase && target.paramIndex < busEqBase + 9)
            {
                const int i = target.paramIndex - busEqBase;
                const auto eqVals = bus.trackEQ ? *bus.trackEQ : defaultEffectParameters(ProcessorKind::equalizer);
                return effectParamDescriptor(target, busCat + " EQ", ProcessorKind::equalizer, i, eqVals[static_cast<std::size_t>(i)]);
            }
            return std::nullopt;
        }
        case AutomationDomain::busEffect:
        {
            if (!juce::isPositiveAndBelow(target.objectId, static_cast<int>(project.buses.size())))
                return std::nullopt;
            const auto& bus = project.buses[static_cast<std::size_t>(target.objectId)];
            if (!juce::isPositiveAndBelow(target.slotIndex, static_cast<int>(bus.effects.size())))
                return std::nullopt;
            const auto& slot = bus.effects[static_cast<std::size_t>(target.slotIndex)];
            const juce::String busName = target.objectId == 0 ? "Master" : ("Insert " + juce::String(target.objectId));
            const juce::String fxCat = busName + " FX " + juce::String(target.slotIndex + 1) + ": " + slot.name;
            if (target.paramIndex == fxMix)
                return makeDescriptor(target, fxCat, "Mix", "", 0.0, 1.0, slot.mix, 0.01);
            if (target.paramIndex == fxBypass)
                return makeDescriptor(target, fxCat, "Bypass", "", 0.0, 1.0, slot.bypass ? 1.0 : 0.0, 1.0, false, true, "Active|Bypassed");
            if (target.paramIndex == fxAmount)
                return makeDescriptor(target, fxCat, "Amount", "", 0.0, 1.0, slot.amount, 0.01);
            const auto specs = effectParameters(slot.kind);
            if (target.paramIndex >= fxParamBase && target.paramIndex < fxParamBase + static_cast<int>(specs.size()))
            {
                const int i = target.paramIndex - fxParamBase;
                const auto vals = slot.parameters ? *slot.parameters : defaultEffectParameters(slot.kind, slot.amount);
                return effectParamDescriptor(target, fxCat, slot.kind, i, vals[static_cast<std::size_t>(i)]);
            }
            return std::nullopt;
        }
        case AutomationDomain::vst3Instrument:
        {
            const auto* ch = project.findChannel(target.objectId);
            if (ch == nullptr || ch->instrument.kind != ProcessorKind::vst3 || target.paramIndex < 0)
                return std::nullopt;
            const juce::String cat = "VST3: " + ch->name;
            if (ch->instrument.runtime && ch->instrument.runtime->plugin())
            {
                const auto& params = ch->instrument.runtime->plugin()->getParameters();
                if (!juce::isPositiveAndBelow(target.paramIndex, params.size()) || params[target.paramIndex] == nullptr)
                    return std::nullopt;
                auto* p = params[target.paramIndex];
                return makeDescriptor(target, cat, p->getName(64), "", 0.0, 1.0, p->getValue(), 0.001);
            }
            const juce::String name = target.displayName.isNotEmpty() ? target.displayName : ("Param " + juce::String(target.paramIndex));
            return makeDescriptor(target, cat, name, "", 0.0, 1.0, 0.0, 0.001);
        }
        case AutomationDomain::vst3Effect:
        {
            if (!juce::isPositiveAndBelow(target.objectId, static_cast<int>(project.buses.size())))
                return std::nullopt;
            const auto& bus = project.buses[static_cast<std::size_t>(target.objectId)];
            if (!juce::isPositiveAndBelow(target.slotIndex, static_cast<int>(bus.effects.size())))
                return std::nullopt;
            const auto& slot = bus.effects[static_cast<std::size_t>(target.slotIndex)];
            if (slot.kind != ProcessorKind::vst3 || target.paramIndex < 0)
                return std::nullopt;
            const juce::String busName = target.objectId == 0 ? "Master" : ("Insert " + juce::String(target.objectId));
            const juce::String fxCat = busName + " FX " + juce::String(target.slotIndex + 1) + ": " + slot.name;
            if (slot.runtime && slot.runtime->plugin())
            {
                const auto& params = slot.runtime->plugin()->getParameters();
                if (!juce::isPositiveAndBelow(target.paramIndex, params.size()) || params[target.paramIndex] == nullptr)
                    return std::nullopt;
                auto* p = params[target.paramIndex];
                return makeDescriptor(target, fxCat, p->getName(64), "", 0.0, 1.0, p->getValue(), 0.001);
            }
            const juce::String name = target.displayName.isNotEmpty() ? target.displayName : ("Param " + juce::String(target.paramIndex));
            return makeDescriptor(target, fxCat, name, "", 0.0, 1.0, 0.0, 0.001);
        }
        case AutomationDomain::audioClip:
        {
            const auto it = std::find_if(project.clips.begin(), project.clips.end(), [&target](const Clip& c)
            {
                return c.id == target.objectId && c.isAudio();
            });
            if (it == project.clips.end())
                return std::nullopt;
            const auto* asset = project.findAsset(it->assetId);
            const auto* linked = asset != nullptr ? project.findSamplerForAsset(*asset) : nullptr;
            const float defGain = linked != nullptr ? linked->mix.gain : 1.0f;
            const float defPan = linked != nullptr ? linked->mix.pan : 0.0f;
            const juce::String acName = asset != nullptr ? asset->file.getFileName() : ("Audio Clip " + juce::String(it->id));
            const juce::String acCat = "Audio Clip: " + acName;
            if (target.paramIndex == acVolume)
                return makeDescriptor(target, acCat, "Volume", "", 0.0, 1.25, defGain, 0.01);
            if (target.paramIndex == acPan)
                return makeDescriptor(target, acCat, "Pan", "", -1.0, 1.0, defPan, 0.01);
            return std::nullopt;
        }
        case AutomationDomain::transportBpm:
        {
            if (target.paramIndex != trBpm)
                return std::nullopt;
            return makeDescriptor(target, "Transport", "Tempo", " BPM", 20.0, 999.0, project.bpm, 0.1);
        }
    }
    return std::nullopt;
}
} // namespace musika::engine
