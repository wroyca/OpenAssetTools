#include "EfxIW5.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <iterator>
#include <numbers>
#include <optional>
#include <sstream>

using namespace IW5;
using namespace IW5::efx;

namespace
{
    constexpr double DEG_TO_RAD = 0.01745329238474369;
    constexpr double DEG_PER_SEC_TO_RAD_PER_MSEC = 1.7453292457503267e-05;
    constexpr double GRAVITY_SCALE = 0.009999999776482582;
    constexpr double SAMPLE_ERROR_SLACK = 0.019999999552965164;
    constexpr double VELOCITY_FLAG_SCALE = 1.0000001111620804e-06;
    constexpr double COLOR_ROUND_BIAS = 9.313225746154785e-10;
    constexpr double ELASTICITY_BASE_NUDGE = 9.999999747378752e-05;
    constexpr double ELASTICITY_AMPLITUDE_NUDGE = 0.00019999999494757503;
    constexpr float TRAIL_WELD_DIST = 0.009999999776482582f;
    constexpr double TRAIL_WELD_DOT = 0.949999988079071;
    constexpr int MAX_SAMPLE_INTERVALS = 80;
    constexpr double VEL_CONE_ANGLE_TO_FRAC = 0.0055554938;
    constexpr double DECAL_FADE_UNITS_PER_SECOND = 8.0;

    float F(const double value)
    {
        return static_cast<float>(value);
    }

    class Tokenizer
    {
    public:
        explicit Tokenizer(std::string text)
            : m_text(std::move(text)),
              m_pos(0)
        {
        }

        bool Next(std::string& token)
        {
            SkipWhitespace();
            if (m_pos >= m_text.size())
                return false;

            const auto c = m_text[m_pos];
            if (c == '"')
            {
                const auto end = m_text.find('"', m_pos + 1);
                token = m_text.substr(m_pos + 1, end == std::string::npos ? std::string::npos : end - m_pos - 1);
                m_pos = end == std::string::npos ? m_text.size() : end + 1;
                return true;
            }

            if (c == '{' || c == '}' || c == ';')
            {
                token.assign(1, c);
                m_pos++;
                return true;
            }

            const auto start = m_pos;
            while (m_pos < m_text.size() && !IsSpace(m_text[m_pos]) && m_text[m_pos] != '{' && m_text[m_pos] != '}' && m_text[m_pos] != ';'
                   && m_text[m_pos] != '"')
                m_pos++;

            token = m_text.substr(start, m_pos - start);
            return true;
        }

        bool Peek(std::string& token)
        {
            const auto pos = m_pos;
            const auto result = Next(token);
            m_pos = pos;
            return result;
        }

    private:
        static bool IsSpace(const char c)
        {
            return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
        }

        void SkipWhitespace()
        {
            while (m_pos < m_text.size())
            {
                if (IsSpace(m_text[m_pos]))
                    m_pos++;
                else if (m_text.compare(m_pos, 2, "//") == 0)
                {
                    const auto end = m_text.find('\n', m_pos);
                    m_pos = end == std::string::npos ? m_text.size() : end + 1;
                }
                else if (m_text.compare(m_pos, 2, "/*") == 0)
                {
                    const auto end = m_text.find("*/", m_pos + 2);
                    m_pos = end == std::string::npos ? m_text.size() : end + 2;
                }
                else
                    break;
            }
        }

        std::string m_text;
        size_t m_pos;
    };

    class ParseError : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };

    class Parser
    {
    public:
        explicit Parser(Tokenizer& tokenizer)
            : m_tokenizer(tokenizer)
        {
        }

        void Parse(Effect& effect)
        {
            if (Token() != "iwfx")
                throw ParseError("Effect needs to be updated from the legacy format");

            const auto version = std::atoi(Token().c_str());
            if (version > FORMAT_VERSION)
                throw ParseError(std::format("Version {} is too high. I can only handle up to {}", version, FORMAT_VERSION));

            std::string token;
            while (m_tokenizer.Next(token))
            {
                if (token == ";")
                    continue;
                if (token == "occlusionQueryDepthBias")
                {
                    effect.occlusionQueryDepthBias = Float();
                    continue;
                }
                if (token == "occlusionQueryFadeIn")
                {
                    effect.occlusionQueryFadeIn = Int();
                    continue;
                }
                if (token == "occlusionQueryFadeOut")
                {
                    effect.occlusionQueryFadeOut = Int();
                    continue;
                }
                if (token == "occlusionQueryScaleRange")
                {
                    Range(effect.occlusionQueryScaleRange);
                    continue;
                }
                if (token == "effectFlags")
                {
                    effect.effectFlags = Int();
                    continue;
                }

                if (token != "{")
                    throw ParseError(std::format("Expected '{{' to start a new segment, found '{}' instead", token));
                if (effect.elems.size() == MAX_ELEMS)
                    throw ParseError(std::format("Cannot have more than {} segments", MAX_ELEMS));

                auto& elem = effect.elems.emplace_back();
                InitDefaultElem(elem, version);
                ParseElem(elem);
            }
        }

    private:
        std::string Token()
        {
            std::string token;
            if (!m_tokenizer.Next(token))
                throw ParseError("Unexpected end of file");

            return token;
        }

        void Expect(const char* expected)
        {
            const auto token = Token();
            if (token != expected)
                throw ParseError(std::format("Expected '{}', found '{}'", expected, token));
        }

        float Float()
        {
            return F(std::strtod(Token().c_str(), nullptr));
        }

        int Int()
        {
            return std::atoi(Token().c_str());
        }

        void Range(FxFloatRange& range)
        {
            range.base = Float();
            range.amplitude = Float();
        }

        void Range(FxIntRange& range)
        {
            range.base = Int();
            range.amplitude = Int();
        }

        void Flags(uint32_t* editorFlags, uint32_t* flags, uint32_t* atlasBehavior)
        {
            uint32_t* targets[]{editorFlags, flags, atlasBehavior};
            for (auto token = Token(); token != ";"; token = Token())
            {
                const auto* flag = std::ranges::find_if(FLAG_NAMES,
                                                        [&token, &targets](const FlagName& candidate)
                                                        {
                                                            return targets[candidate.group] && token == candidate.name;
                                                        });
                if (flag == std::end(FLAG_NAMES))
                    throw ParseError(std::format("Unknown flag '{}'", token));

                auto& target = *targets[flag->group];
                target = (target & ~flag->mask) | flag->value;
            }
        }

        void ParseCurve(Curve& curve, const int dimensions, const float min, const float max)
        {
            Expect("{");
            curve.dimensions = dimensions;
            curve.keys.clear();

            const auto stride = static_cast<size_t>(dimensions + 1);
            for (auto token = Token(); token != "}"; token = Token())
            {
                if (curve.keys.size() == 512u)
                    throw ParseError(std::format("{}-dimensional values cannot have more than {} keys", dimensions, 512u / stride));

                auto value = F(std::strtod(token.c_str(), nullptr));
                if (curve.keys.size() % stride != 0)
                {
                    const auto clamped = F(static_cast<double>(value) - max) >= 0.0f ? max : value;
                    value = F(static_cast<double>(min) - value) >= 0.0f ? min : clamped;
                }

                curve.keys.emplace_back(value);
            }

            if (curve.keys.size() % stride != 0)
                throw ParseError("Curve has a partial key");

            const auto keyCount = curve.keys.size() / stride;
            if (keyCount < 2)
                throw ParseError("Curves must always have at least 2 keys");
            if (curve.keys[0] != 0.0f || curve.keys[(keyCount - 1) * stride] != 1.0f)
                throw ParseError("Curves must always start at time 0 and end at time 1");

            for (auto i = 1uz; i < keyCount; i++)
            {
                if (!(curve.keys[(i - 1) * stride] < curve.keys[i * stride]))
                    throw ParseError(std::format(
                        "Curves times must be monotonically increasing (key {} is at {} <= {})", i, curve.keys[i * stride], curve.keys[(i - 1) * stride]));
            }
        }

        void ParseGraph(Graph& graph, const int dimensions, const float min, const float max)
        {
            graph.scale = Float();
            Expect("{");
            ParseCurve(graph.curves[0], dimensions, min, max);
            ParseCurve(graph.curves[1], dimensions, min, max);
            Expect("}");
        }

        void ParseVisuals(Elem& elem, const unsigned char elemType)
        {
            if (elem.elemType != ELEM_TYPE_NONE)
                throw ParseError("More than one type of visuals present in effect element");

            elem.elemType = elemType;
            if (elemType == FX_ELEM_TYPE_OMNI_LIGHT || elemType == FX_ELEM_TYPE_SPOT_LIGHT)
            {
                std::string next;
                if (!m_tokenizer.Peek(next) || next != "{")
                    return;

                Expect("{");
                for (auto token = Token(); token != "}"; token = Token())
                {
                    if (!elem.visuals.empty())
                        throw ParseError("More than 1 light def in a light");

                    elem.visuals.emplace_back().name = token;
                }
                return;
            }

            const auto max = elemType == FX_ELEM_TYPE_DECAL ? MAX_DECAL_VISUALS : MAX_VISUALS;
            Expect("{");
            for (auto token = Token(); token != "}"; token = Token())
            {
                if (elem.visuals.size() == max)
                    throw ParseError(std::format("More than {} visuals in array", max));

                elem.visuals.emplace_back().name = token;
            }
        }

        void ParseTrailDef(Elem& elem)
        {
            Expect("{");
            elem.trailVerts.clear();
            for (auto token = Token(); token != "}"; token = Token())
            {
                if (elem.trailVerts.size() == MAX_TRAIL_VERTS)
                    throw ParseError("ran out of trail verts in edElemDef->trailDef");

                auto& vertex = elem.trailVerts.emplace_back();
                vertex.pos[0] = F(std::strtod(token.c_str(), nullptr));
                vertex.pos[1] = Float();
                vertex.texCoord = Float();
            }

            Expect("{");
            elem.trailInds.clear();
            for (auto token = Token(); token != "}"; token = Token())
            {
                if (elem.trailInds.size() == MAX_TRAIL_INDS)
                    throw ParseError("ran out of trail inds in edElemDef->trailDef");

                elem.trailInds.emplace_back(static_cast<uint16_t>(std::atoi(token.c_str())));
            }
        }

        std::string EffectName()
        {
            auto name = Token();
            std::ranges::transform(name,
                                   name.begin(),
                                   [](const unsigned char c)
                                   {
                                       return static_cast<char>(std::tolower(c));
                                   });
            return name;
        }

        void ParseElem(Elem& elem)
        {
            for (auto field = Token(); field != "}"; field = Token())
            {
                if (field == ";")
                    continue;

                if (field == "name")
                    elem.name = Token().substr(0, 47);
                else if (field == "editorFlags" || field == "flags")
                    Flags(&elem.editorFlags, &elem.flags, nullptr);
                else if (field == "spawnRange")
                    Range(elem.spawnRange);
                else if (field == "fadeInRange")
                    Range(elem.fadeInRange);
                else if (field == "fadeOutRange")
                    Range(elem.fadeOutRange);
                else if (field == "spawnFrustumCullRadius")
                    elem.spawnFrustumCullRadius = Float();
                else if (field == "spawnLooping")
                    Range(elem.spawnLooping);
                else if (field == "spawnOneShot")
                    Range(elem.spawnOneShot);
                else if (field == "spawnDelayMsec")
                    Range(elem.spawnDelayMsec);
                else if (field == "lifeSpanMsec")
                    Range(elem.lifeSpanMsec);
                else if (field == "spawnOrgX")
                    Range(elem.spawnOrigin[0]);
                else if (field == "spawnOrgY")
                    Range(elem.spawnOrigin[1]);
                else if (field == "spawnOrgZ")
                    Range(elem.spawnOrigin[2]);
                else if (field == "spawnOffsetRadius")
                    Range(elem.spawnOffsetRadius);
                else if (field == "spawnOffsetHeight")
                    Range(elem.spawnOffsetHeight);
                else if (field == "spawnAnglePitch")
                    Range(elem.spawnAngles[0]);
                else if (field == "spawnAngleYaw")
                    Range(elem.spawnAngles[1]);
                else if (field == "spawnAngleRoll")
                    Range(elem.spawnAngles[2]);
                else if (field == "angleVelPitch")
                    Range(elem.angularVelocity[0]);
                else if (field == "angleVelYaw")
                    Range(elem.angularVelocity[1]);
                else if (field == "angleVelRoll")
                    Range(elem.angularVelocity[2]);
                else if (field == "initialRot")
                    Range(elem.initialRotation);
                else if (field == "gravity")
                    Range(elem.gravity);
                else if (field == "elasticity")
                    Range(elem.elasticity);
                else if (field == "atlasBehavior")
                    Flags(nullptr, nullptr, &elem.atlasBehavior);
                else if (field == "atlasIndex")
                    elem.atlasIndex = Int();
                else if (field == "atlasFps")
                    elem.atlasFps = Int();
                else if (field == "atlasLoopCount")
                    elem.atlasLoopCount = Int();
                else if (field == "atlasColIndexBits")
                    elem.atlasColIndexBits = Int();
                else if (field == "atlasRowIndexBits")
                    elem.atlasRowIndexBits = Int();
                else if (field == "atlasEntryCount")
                    elem.atlasEntryCount = Int();
                else if (field == "velGraph0X")
                    ParseGraph(elem.velGraphs[0][0], 1, -0.5f, 0.5f);
                else if (field == "velGraph0Y")
                    ParseGraph(elem.velGraphs[0][1], 1, -0.5f, 0.5f);
                else if (field == "velGraph0Z")
                    ParseGraph(elem.velGraphs[0][2], 1, -0.5f, 0.5f);
                else if (field == "velGraph1X")
                    ParseGraph(elem.velGraphs[1][0], 1, -0.5f, 0.5f);
                else if (field == "velGraph1Y")
                    ParseGraph(elem.velGraphs[1][1], 1, -0.5f, 0.5f);
                else if (field == "velGraph1Z")
                    ParseGraph(elem.velGraphs[1][2], 1, -0.5f, 0.5f);
                else if (field == "rotGraph")
                    ParseGraph(elem.rotGraph, 1, -0.5f, 0.5f);
                else if (field == "sizeGraph0")
                    ParseGraph(elem.sizeGraphs[0], 1, -1.0f, 1.0f);
                else if (field == "sizeGraph1")
                    ParseGraph(elem.sizeGraphs[1], 1, -1.0f, 1.0f);
                else if (field == "scaleGraph")
                    ParseGraph(elem.scaleGraph, 1, -1.0f, 1.0f);
                else if (field == "colorGraph")
                    ParseGraph(elem.colorGraph, 3, 0.0f, 1.0f);
                else if (field == "alphaGraph")
                    ParseGraph(elem.alphaGraph, 1, 0.0f, 1.0f);
                else if (field == "lightingFrac")
                    elem.lightingFrac = Float();
                else if (field == "decalFadeInTime")
                    elem.decalFadeInTime = Float();
                else if (field == "collOffset")
                {
                    elem.collOffset[0] = Float();
                    elem.collOffset[1] = Float();
                    elem.collOffset[2] = Float();
                }
                else if (field == "collRadius")
                    elem.collRadius = Float();
                else if (field == "fxOnImpact")
                    elem.fxOnImpact = EffectName();
                else if (field == "fxOnDeath")
                    elem.fxOnDeath = EffectName();
                else if (field == "sortOrder")
                    elem.sortOrder = Int();
                else if (field == "emission")
                    elem.emission = EffectName();
                else if (field == "emitDist")
                    Range(elem.emitDist);
                else if (field == "emitDistVariance")
                    Range(elem.emitDistVariance);
                else if (field == "trailRepeatTime")
                    static_cast<void>(Float());
                else if (field == "trailSplitDist")
                    elem.trailSplitDist = Int();
                else if (field == "trailSplitArcDist")
                    elem.trailSplitArcDist = Int();
                else if (field == "trailSplitTime")
                    elem.trailSplitTime = Int();
                else if (field == "trailScrollTime")
                    elem.trailScrollTime = Float();
                else if (field == "trailRepeatDist")
                    elem.trailRepeatDist = Int();
                else if (field == "trailDef")
                    ParseTrailDef(elem);
                else if (field == "sparkFountainGravity")
                    elem.sparkFountainGravity = Float();
                else if (field == "sparkFountainBounceFrac")
                    elem.sparkFountainBounceFrac = Float();
                else if (field == "sparkFountainBounceRand")
                    elem.sparkFountainBounceRand = Float();
                else if (field == "sparkFountainSparkSpacing")
                    elem.sparkFountainSparkSpacing = Float();
                else if (field == "sparkFountainSparkLength")
                    elem.sparkFountainSparkLength = Float();
                else if (field == "sparkFountainSparkCount")
                    elem.sparkFountainSparkCount = Int();
                else if (field == "sparkFountainLoopTime")
                    elem.sparkFountainLoopTime = Float();
                else if (field == "sparkFountainVelMin")
                    elem.sparkFountainVelMin = Float();
                else if (field == "sparkFountainVelMax")
                    elem.sparkFountainVelMax = Float();
                else if (field == "sparkFountainVelConeAngle")
                    elem.sparkFountainVelConeAngle = Float();
                else if (field == "sparkFountainRestSpeed")
                    elem.sparkFountainRestSpeed = Float();
                else if (field == "sparkFountainBoostTime")
                    elem.sparkFountainBoostTime = Float();
                else if (field == "sparkFountainBoostFactor")
                    elem.sparkFountainBoostFactor = Float();
                else if (field == "randomSeed")
                    elem.randomSeed = Int();
                else if (field == "velocityFlags")
                    elem.velocityFlags = Int();
                else if (field == "spotLightFovInnerFraction")
                {
                    elem.hasSpotLightDef = true;
                    elem.spotLightDef.fovInnerFraction = Float();
                }
                else if (field == "spotLightStartRadius")
                {
                    elem.hasSpotLightDef = true;
                    elem.spotLightDef.startRadius = Float();
                }
                else if (field == "spotLightEndRadius")
                {
                    elem.hasSpotLightDef = true;
                    elem.spotLightDef.endRadius = Float();
                }
                else if (field == "spotLightBrightness")
                {
                    elem.hasSpotLightDef = true;
                    elem.spotLightDef.brightness = Float();
                }
                else if (field == "spotLightMaxLength")
                {
                    elem.hasSpotLightDef = true;
                    elem.spotLightDef.maxLength = Float();
                }
                else if (field == "spotLightExponent")
                {
                    elem.hasSpotLightDef = true;
                    elem.spotLightDef.exponent = Int();
                }
                else if (field == "sparkFountainCollisionXY" || field == "sparkFountainCollisionZMin" || field == "sparkFountainCollisionZMax")
                    static_cast<void>(Float());
                else
                {
                    const auto* keyword = std::ranges::find(VISUAL_KEYWORDS, field);
                    if (keyword == std::end(VISUAL_KEYWORDS))
                        throw ParseError(std::format("unknown field '{}'", field));

                    ParseVisuals(elem, static_cast<unsigned char>(std::distance(std::begin(VISUAL_KEYWORDS), keyword)));
                }
            }

            if (elem.elemType == ELEM_TYPE_NONE)
                throw ParseError("no visual type specified");
        }

        Tokenizer& m_tokenizer;
    };

    std::string FormatFloat(const float value)
    {
        auto text = std::format("{}", value);
        if (F(std::strtod(text.c_str(), nullptr)) != value || std::signbit(F(std::strtod(text.c_str(), nullptr))) != std::signbit(value))
            text = std::format("{:.17g}", static_cast<double>(value));

        return text;
    }

    class Writer
    {
    public:
        explicit Writer(std::ostream& stream)
            : m_stream(stream)
        {
        }

        void Write(const Effect& effect)
        {
            m_stream << "iwfx " << FORMAT_VERSION << "\n";
            m_stream << "\n";
            Scalar("occlusionQueryDepthBias", effect.occlusionQueryDepthBias);
            Int("occlusionQueryFadeIn", effect.occlusionQueryFadeIn);
            Int("occlusionQueryFadeOut", effect.occlusionQueryFadeOut);
            Range("occlusionQueryScaleRange", effect.occlusionQueryScaleRange);
            if (effect.effectFlags)
                Int("effectFlags", *effect.effectFlags);
            for (const auto& elem : effect.elems)
            {
                m_stream << "\n{\n";
                WriteElem(elem);
                m_stream << "}\n";
            }
        }

    private:
        void Key(const char* key)
        {
            m_stream << '\t' << key;
        }

        void Range(const char* key, const FxFloatRange& range)
        {
            Key(key);
            m_stream << ' ' << FormatFloat(range.base) << ' ' << FormatFloat(range.amplitude) << ";\n";
        }

        void Range(const char* key, const FxIntRange& range)
        {
            Key(key);
            m_stream << ' ' << range.base << ' ' << range.amplitude << ";\n";
        }

        void Scalar(const char* key, const float value)
        {
            Key(key);
            m_stream << ' ' << FormatFloat(value) << ";\n";
        }

        void Int(const char* key, const int value)
        {
            Key(key);
            m_stream << ' ' << value << ";\n";
        }

        void String(const char* key, const std::string& value)
        {
            Key(key);
            m_stream << " \"" << value << "\";\n";
        }

        void Flags(const char* key, const FlagGroup group, const uint32_t value)
        {
            Key(key);
            auto remaining = value;
            for (const auto& flag : FLAG_NAMES)
            {
                if (flag.group != group || (value & flag.mask) != flag.value)
                    continue;
                if (flag.value == 0u && (remaining & flag.mask) != 0u)
                    continue;

                m_stream << ' ' << flag.name;
                remaining &= ~flag.mask;
            }
            m_stream << ";\n";
        }

        void Curve(const efx::Curve& curve)
        {
            m_stream << "\t\t{\n";
            const auto stride = static_cast<size_t>(curve.dimensions + 1);
            for (auto i = 0uz; i < curve.keys.size(); i += stride)
            {
                m_stream << "\t\t\t";
                for (auto j = 0uz; j < stride; j++)
                    m_stream << (j ? " " : "") << FormatFloat(curve.keys[i + j]);
                m_stream << '\n';
            }
            m_stream << "\t\t}\n";
        }

        void Graph(const char* key, const efx::Graph& graph)
        {
            Key(key);
            m_stream << ' ' << FormatFloat(graph.scale) << "\n\t{\n";
            Curve(graph.curves[0]);
            Curve(graph.curves[1]);
            m_stream << "\t};\n";
        }

        void Visuals(const Elem& elem)
        {
            Key(VISUAL_KEYWORDS[elem.elemType]);
            if ((elem.elemType == FX_ELEM_TYPE_OMNI_LIGHT || elem.elemType == FX_ELEM_TYPE_SPOT_LIGHT) && elem.visuals.empty())
            {
                m_stream << ";\n";
                return;
            }

            m_stream << "\n\t{\n";
            for (const auto& visual : elem.visuals)
                m_stream << "\t\t\"" << visual.name << "\"\n";
            m_stream << "\t};\n";
        }

        void TrailDef(const Elem& elem)
        {
            Key("trailDef");
            m_stream << "\n\t{\n";
            for (const auto& vertex : elem.trailVerts)
                m_stream << "\t\t" << FormatFloat(vertex.pos[0]) << ' ' << FormatFloat(vertex.pos[1]) << ' ' << FormatFloat(vertex.texCoord) << '\n';
            m_stream << "\t} {\n";
            for (const auto index : elem.trailInds)
                m_stream << "\t\t" << index << '\n';
            m_stream << "\t};\n";
        }

        void WriteElem(const Elem& elem)
        {
            String("name", elem.name);
            Flags("editorFlags", FLAG_GROUP_EDITOR, elem.editorFlags);
            Flags("flags", FLAG_GROUP_ELEM, elem.flags);
            Range("spawnRange", elem.spawnRange);
            Range("fadeInRange", elem.fadeInRange);
            Range("fadeOutRange", elem.fadeOutRange);
            Scalar("spawnFrustumCullRadius", elem.spawnFrustumCullRadius);
            Range("spawnLooping", elem.spawnLooping);
            Range("spawnOneShot", elem.spawnOneShot);
            Range("spawnDelayMsec", elem.spawnDelayMsec);
            Range("lifeSpanMsec", elem.lifeSpanMsec);
            Range("spawnOrgX", elem.spawnOrigin[0]);
            Range("spawnOrgY", elem.spawnOrigin[1]);
            Range("spawnOrgZ", elem.spawnOrigin[2]);
            Range("spawnOffsetRadius", elem.spawnOffsetRadius);
            Range("spawnOffsetHeight", elem.spawnOffsetHeight);
            Range("spawnAnglePitch", elem.spawnAngles[0]);
            Range("spawnAngleYaw", elem.spawnAngles[1]);
            Range("spawnAngleRoll", elem.spawnAngles[2]);
            Range("angleVelPitch", elem.angularVelocity[0]);
            Range("angleVelYaw", elem.angularVelocity[1]);
            Range("angleVelRoll", elem.angularVelocity[2]);
            Range("initialRot", elem.initialRotation);
            Range("gravity", elem.gravity);
            Range("elasticity", elem.elasticity);
            Flags("atlasBehavior", FLAG_GROUP_ATLAS, elem.atlasBehavior);
            Int("atlasIndex", elem.atlasIndex);
            Int("atlasFps", elem.atlasFps);
            Int("atlasLoopCount", elem.atlasLoopCount);
            Int("atlasColIndexBits", elem.atlasColIndexBits);
            Int("atlasRowIndexBits", elem.atlasRowIndexBits);
            Int("atlasEntryCount", elem.atlasEntryCount);
            Graph("velGraph0X", elem.velGraphs[0][0]);
            Graph("velGraph0Y", elem.velGraphs[0][1]);
            Graph("velGraph0Z", elem.velGraphs[0][2]);
            Graph("velGraph1X", elem.velGraphs[1][0]);
            Graph("velGraph1Y", elem.velGraphs[1][1]);
            Graph("velGraph1Z", elem.velGraphs[1][2]);
            Graph("rotGraph", elem.rotGraph);
            Graph("sizeGraph0", elem.sizeGraphs[0]);
            Graph("sizeGraph1", elem.sizeGraphs[1]);
            Graph("scaleGraph", elem.scaleGraph);
            Graph("colorGraph", elem.colorGraph);
            Graph("alphaGraph", elem.alphaGraph);
            Scalar("lightingFrac", elem.lightingFrac);
            Scalar("decalFadeInTime", elem.decalFadeInTime);
            Key("collOffset");
            m_stream << ' ' << FormatFloat(elem.collOffset[0]) << ' ' << FormatFloat(elem.collOffset[1]) << ' ' << FormatFloat(elem.collOffset[2]) << ";\n";
            Scalar("collRadius", elem.collRadius);
            String("fxOnImpact", elem.fxOnImpact);
            String("fxOnDeath", elem.fxOnDeath);
            Int("sortOrder", elem.sortOrder);
            String("emission", elem.emission);
            Range("emitDist", elem.emitDist);
            Range("emitDistVariance", elem.emitDistVariance);
            Int("trailSplitDist", elem.trailSplitDist);
            Int("trailSplitArcDist", elem.trailSplitArcDist);
            Int("trailSplitTime", elem.trailSplitTime);
            Scalar("trailScrollTime", elem.trailScrollTime);
            Int("trailRepeatDist", elem.trailRepeatDist);
            if (elem.elemType == FX_ELEM_TYPE_TRAIL)
                TrailDef(elem);
            if (elem.elemType == FX_ELEM_TYPE_SPARK_FOUNTAIN)
            {
                Scalar("sparkFountainGravity", elem.sparkFountainGravity);
                Scalar("sparkFountainBounceFrac", elem.sparkFountainBounceFrac);
                Scalar("sparkFountainBounceRand", elem.sparkFountainBounceRand);
                Scalar("sparkFountainSparkSpacing", elem.sparkFountainSparkSpacing);
                Scalar("sparkFountainSparkLength", elem.sparkFountainSparkLength);
                Int("sparkFountainSparkCount", elem.sparkFountainSparkCount);
                Scalar("sparkFountainLoopTime", elem.sparkFountainLoopTime);
                Scalar("sparkFountainVelMin", elem.sparkFountainVelMin);
                Scalar("sparkFountainVelMax", elem.sparkFountainVelMax);
                Scalar("sparkFountainVelConeAngle", elem.sparkFountainVelConeAngle);
                Scalar("sparkFountainRestSpeed", elem.sparkFountainRestSpeed);
                Scalar("sparkFountainBoostTime", elem.sparkFountainBoostTime);
                Scalar("sparkFountainBoostFactor", elem.sparkFountainBoostFactor);
            }
            Int("randomSeed", elem.randomSeed);
            if (elem.velocityFlags)
                Int("velocityFlags", *elem.velocityFlags);
            if (elem.hasSpotLightDef)
            {
                Scalar("spotLightFovInnerFraction", elem.spotLightDef.fovInnerFraction);
                Scalar("spotLightStartRadius", elem.spotLightDef.startRadius);
                Scalar("spotLightEndRadius", elem.spotLightDef.endRadius);
                Scalar("spotLightBrightness", elem.spotLightDef.brightness);
                Scalar("spotLightMaxLength", elem.spotLightDef.maxLength);
                Int("spotLightExponent", elem.spotLightDef.exponent);
            }
            Visuals(elem);
        }

        std::ostream& m_stream;
    };

    float Interpolate(const float t0, const float v0, const float t1, const float v1, const float t)
    {
        return F(static_cast<double>(v0) + ((static_cast<double>(t) - t0) * (static_cast<double>(v1) - v0)) / (static_cast<double>(t1) - t0));
    }

    void InterpolateVector(const int dimensions, const float t0, const float* v0, const float t1, const float* v1, const float t, float* out)
    {
        const auto q = F((static_cast<double>(t) - t0) / (static_cast<double>(t1) - t0));
        for (auto i = 0; i < dimensions; i++)
            out[i] = F((static_cast<double>(v1[i]) - v0[i]) * q + v0[i]);
    }

    size_t Segment(const Curve& curve, const float t)
    {
        const auto stride = static_cast<size_t>(curve.dimensions + 1);
        const auto keyCount = curve.KeyCount();
        auto current = 0uz;
        while (current + 2 < keyCount && curve.keys[(current + 1) * stride] < t)
            current++;

        return current;
    }

    float SampleScalar(const Curve& curve, const float t)
    {
        const auto* key = &curve.keys[Segment(curve, t) * 2];
        return Interpolate(key[0], key[1], key[2], key[3], t);
    }

    void SampleColor(const Curve& curve, const float t, float* out)
    {
        const auto* key = &curve.keys[Segment(curve, t) * 4];
        const auto q = F((static_cast<double>(t) - key[0]) / (static_cast<double>(key[4]) - key[0]));
        for (auto i = 0; i < 3; i++)
            out[i] = F((static_cast<double>(key[5 + i]) - key[1 + i]) * q + key[1 + i]);
    }

    float CurveError(const Curve& curve, const int intervals, const float cutoff)
    {
        const auto dimensions = curve.dimensions;
        const auto stride = dimensions + 1;
        const auto keyCount = static_cast<int>(curve.KeyCount());
        const auto& keys = curve.keys;

        auto maxError = 0.0f;
        auto previousTime = 0.0f;
        float previous[3]{};
        std::copy_n(&keys[1], dimensions, previous);

        auto start = 1;
        const auto intervalsF = static_cast<float>(intervals);
        for (auto sample = 1; sample <= intervals; sample++)
        {
            const auto sampleF = static_cast<float>(sample);
            auto end = start;
            while (end < keyCount - 1 && static_cast<double>(keys[end * stride]) * intervalsF < sampleF)
                end++;

            const auto time = F(static_cast<double>(sampleF) / intervalsF);
            float current[3];
            InterpolateVector(dimensions, keys[(end - 1) * stride], &keys[(end - 1) * stride + 1], keys[end * stride], &keys[end * stride + 1], time, current);

            for (auto key = start; key < end; key++)
            {
                float line[3];
                InterpolateVector(dimensions, previousTime, previous, time, current, keys[key * stride], line);
                for (auto i = 0; i < dimensions; i++)
                {
                    const auto error = std::fabs(F(static_cast<double>(keys[key * stride + 1 + i]) - line[i]));
                    if (error > maxError)
                    {
                        maxError = error;
                        if (error > cutoff)
                            return error;
                    }
                }
            }

            std::copy_n(current, dimensions, previous);
            previousTime = time;
            start = end;
        }

        return maxError;
    }

    int SampleCount(const std::vector<const Curve*>& curves, const int maxIntervals)
    {
        auto chosen = 1;
        auto best = FLT_MAX;
        for (auto intervals = 1; intervals <= maxIntervals; intervals++)
        {
            auto maxError = 0.0f;
            for (const auto* curve : curves)
            {
                const auto error = CurveError(*curve, intervals, best);
                if (maxError < error)
                {
                    maxError = error;
                    if (best < error)
                        break;
                }
            }

            if (maxError < best)
            {
                chosen = intervals;
                best = F(static_cast<double>(maxError) - SAMPLE_ERROR_SLACK);
                if (best <= 0.0f)
                    break;
            }
        }

        return chosen + 1;
    }

    int MaxSampleIntervals(const Elem& elem)
    {
        const auto life = elem.lifeSpanMsec.base + elem.lifeSpanMsec.amplitude / 2;
        return std::min(life / 100, MAX_SAMPLE_INTERVALS);
    }

    void Routing(const Elem& elem, int (&routing)[5])
    {
        std::ranges::fill(routing, ROUTE_NONE);
        switch (elem.elemType)
        {
        case FX_ELEM_TYPE_SPRITE_BILLBOARD:
        case FX_ELEM_TYPE_SPRITE_ORIENTED:
        case FX_ELEM_TYPE_TAIL:
        case FX_ELEM_TYPE_TRAIL:
            routing[0] = ROUTE_RGBA;
            routing[1] = ROUTE_SIZE_0;
            routing[2] = elem.elemType == FX_ELEM_TYPE_TAIL || (elem.flags & 0x10000000u) ? ROUTE_SIZE_1 : ROUTE_SIZE_0;
            routing[4] = ROUTE_ROTATION;
            break;
        case FX_ELEM_TYPE_CLOUD:
        case FX_ELEM_TYPE_SPARK_CLOUD:
            routing[0] = ROUTE_RGBA;
            routing[1] = ROUTE_SIZE_0;
            routing[2] = ROUTE_SIZE_1;
            routing[3] = ROUTE_SCALE;
            break;
        case FX_ELEM_TYPE_SPARK_FOUNTAIN:
            routing[0] = ROUTE_RGBA;
            routing[1] = ROUTE_SIZE_0;
            routing[2] = ROUTE_SIZE_0;
            routing[3] = ROUTE_SCALE;
            break;
        case FX_ELEM_TYPE_MODEL:
        case FX_ELEM_TYPE_SOUND:
            routing[3] = ROUTE_SCALE;
            break;
        case FX_ELEM_TYPE_OMNI_LIGHT:
            routing[0] = ROUTE_RGBA;
            routing[1] = ROUTE_SIZE_0;
            routing[3] = ROUTE_SCALE;
            break;
        case FX_ELEM_TYPE_SPOT_LIGHT:
            routing[0] = ROUTE_RGBA;
            routing[1] = ROUTE_SIZE_0;
            routing[2] = ROUTE_SIZE_1;
            routing[3] = ROUTE_SCALE;
            routing[4] = ROUTE_ROTATION;
            break;
        case FX_ELEM_TYPE_DECAL:
            routing[0] = ROUTE_RGBA;
            routing[1] = ROUTE_SIZE_0;
            routing[4] = ROUTE_ROTATION;
            break;
        default:
            break;
        }
    }

    FxFloatRange Normalized(const FxFloatRange& range)
    {
        if (range.amplitude < 0.0f)
            return {F(static_cast<double>(range.base) + range.amplitude), -range.amplitude};

        return range;
    }

    FxIntRange Normalized(const FxIntRange& range)
    {
        if (range.amplitude < 0)
            return {static_cast<int>(static_cast<unsigned>(range.base) + static_cast<unsigned>(range.amplitude)),
                    static_cast<int>(0u - static_cast<unsigned>(range.amplitude))};

        return range;
    }

    FxFloatRange Scaled(const FxFloatRange& range, const double scale)
    {
        return {F(range.base * scale), F(range.amplitude * scale)};
    }

    void ColorBytes(const float (&rgb)[3], const float alpha, unsigned char (&color)[4])
    {
        const auto toByte = [](const float value)
        {
            const auto scaled = F(static_cast<double>(value) * 255.0);
            const auto rounded = static_cast<int>(std::nearbyint(static_cast<double>(scaled) + COLOR_ROUND_BIAS));
            if (rounded >= 255)
                return static_cast<unsigned char>(255);
            if (rounded <= 0)
                return static_cast<unsigned char>(0);

            return static_cast<unsigned char>(rounded);
        };

        color[2] = toByte(rgb[0]);
        color[1] = toByte(rgb[1]);
        color[0] = toByte(rgb[2]);
        color[3] = toByte(alpha);
    }

    void Normalize2(float (&v)[2])
    {
        const auto length = std::sqrt(v[0] * v[0] + v[1] * v[1]);
        const auto scale = 1.0f / (-length < 0.0f ? length : 1.0f);
        v[0] = v[0] * scale;
        v[1] = v[1] * scale;
    }

    float Distance2(const float* a, const float* b)
    {
        const auto dx = b[0] - a[0];
        const auto dy = b[1] - a[1];
        return std::sqrt(dx * dx + dy * dy);
    }

    class ElemConverter
    {
    public:
        ElemConverter(const Elem& elem, FxElemDef& out, MemoryManager& memory)
            : m_elem(elem),
              m_out(out),
              m_memory(memory)
        {
        }

        void Convert(const int velStateCount, const int visStateCount)
        {
            const auto& e = m_elem;
            auto& o = m_out;
            o = {};

            o.flags = static_cast<int>(e.flags);
            if (e.editorFlags & ED_LOOPING)
            {
                o.spawn.looping.intervalMsec = e.spawnLooping.base;
                o.spawn.looping.count = e.spawnLooping.amplitude ? e.spawnLooping.amplitude : INT32_MAX;
                if (o.spawn.looping.intervalMsec <= 0)
                    o.spawn.looping.intervalMsec = 1;
            }
            else
                o.spawn.oneShot.count = e.spawnOneShot;

            o.spawnRange = Normalized(e.spawnRange);
            o.fadeInRange = Normalized(e.fadeInRange);
            o.fadeOutRange = Normalized(e.fadeOutRange);
            o.spawnFrustumCullRadius = e.spawnFrustumCullRadius;
            o.spawnDelayMsec = Normalized(e.spawnDelayMsec);
            o.lifeSpanMsec = Normalized(e.lifeSpanMsec);
            for (auto i = 0; i < 3; i++)
                o.spawnOrigin[i] = Normalized(e.spawnOrigin[i]);
            o.spawnOffsetRadius = Normalized(e.spawnOffsetRadius);
            o.spawnOffsetHeight = Normalized(e.spawnOffsetHeight);
            for (auto i = 0; i < 3; i++)
                o.spawnAngles[i] = Scaled(e.spawnAngles[i], DEG_TO_RAD);
            for (auto i = 0; i < 3; i++)
                o.angularVelocity[i] = Scaled(e.angularVelocity[i], DEG_PER_SEC_TO_RAD_PER_MSEC);
            o.initialRotation = Scaled(e.initialRotation, DEG_TO_RAD);
            o.gravity = Scaled(e.gravity, GRAVITY_SCALE);
            if (!(o.gravity.base == 0.0f) || !(o.gravity.amplitude == 0.0f))
                o.flags |= 0x4000000;

            o.reflectionFactor = Normalized(e.elasticity);
            if (!(0.0f <= o.reflectionFactor.base) || !(static_cast<double>(o.reflectionFactor.base) + o.reflectionFactor.amplitude <= 1.0))
            {
                o.reflectionFactor.base = F(static_cast<double>(o.reflectionFactor.base) + ELASTICITY_BASE_NUDGE);
                o.reflectionFactor.amplitude = F(static_cast<double>(o.reflectionFactor.amplitude) - ELASTICITY_AMPLITUDE_NUDGE);
            }

            ConvertAtlas();

            o.elemType = static_cast<char>(e.elemType);
            o.visualCount = static_cast<char>(e.visuals.size());
            o.velIntervalCount = static_cast<char>(velStateCount - 1);
            o.visStateIntervalCount = static_cast<char>(visStateCount ? visStateCount - 1 : 0);

            o.velSamples = m_memory.Alloc<FxElemVelStateSample>(static_cast<unsigned char>(o.velIntervalCount) + 1u);
            o.visSamples = o.visStateIntervalCount ? m_memory.Alloc<FxElemVisStateSample>(static_cast<unsigned char>(o.visStateIntervalCount) + 1u) : nullptr;

            ConvertVelocity();
            if (visStateCount)
                ConvertVisualStates();

            ConvertVisuals();

            o.lightingFrac = static_cast<char>(static_cast<int>(static_cast<double>(e.lightingFrac) * 255.0));
            o.useItemClip = static_cast<char>((e.editorFlags >> 17) & 1u);

            if (e.editorFlags & ED_BOUNDING_SPHERE)
            {
                for (auto i = 0; i < 3; i++)
                {
                    o.collBounds.midPoint.v[i] = e.collOffset[i];
                    o.collBounds.halfSize.v[i] = e.collRadius;
                }
            }

            o.effectOnImpact.name = (e.editorFlags & ED_PLAY_ON_TOUCH) && !e.fxOnImpact.empty() ? m_memory.Dup(e.fxOnImpact.c_str()) : nullptr;
            o.effectOnDeath.name = (e.editorFlags & ED_PLAY_ON_DEATH) && !e.fxOnDeath.empty() ? m_memory.Dup(e.fxOnDeath.c_str()) : nullptr;
            o.effectEmitted.name = (e.editorFlags & ED_PLAY_ON_RUN) && !e.emission.empty() ? m_memory.Dup(e.emission.c_str()) : nullptr;
            o.emitDist = Normalized(e.emitDist);
            o.emitDistVariance = Normalized(e.emitDistVariance);

            if (e.elemType == FX_ELEM_TYPE_TRAIL)
                ConvertTrail();
            else if (e.elemType == FX_ELEM_TYPE_SPARK_FOUNTAIN)
                ConvertSparkFountain();
            else if (e.elemType == FX_ELEM_TYPE_SPOT_LIGHT && e.hasSpotLightDef)
            {
                auto* spotLight = m_memory.Alloc<FxSpotLightDef>();
                *spotLight = e.spotLightDef;
                o.extended.spotLightDef = spotLight;
            }

            o.randomSeed = e.randomSeed;

            if (e.editorFlags & ED_DECAL_FADE_IN)
            {
                const auto units = static_cast<int>(static_cast<double>(e.decalFadeInTime) * DECAL_FADE_UNITS_PER_SECOND + 0.5);
                o.fadeInfo = static_cast<char>(units >= 255 ? 255 : (units <= 0 ? 0 : units));
            }

            o.sortOrder = static_cast<char>(e.sortOrder >= 255 ? 255 : (e.sortOrder <= 0 ? 0 : e.sortOrder));
        }

    private:
        static unsigned char IndexBits(const unsigned count)
        {
            unsigned char bits = 0;
            while ((1u << bits) < count)
                bits++;

            return bits;
        }

        const Material* AtlasMaterial() const
        {
            if (m_elem.visuals.empty())
                return nullptr;
            if (m_elem.visuals[0].atlasMaterial)
                return m_elem.visuals[0].atlasMaterial;
            if (m_elem.elemType == FX_ELEM_TYPE_DECAL)
                return m_elem.visuals[0].marks[0];

            return static_cast<const Material*>(m_elem.visuals[0].asset);
        }

        void ConvertAtlas()
        {
            const auto& e = m_elem;
            auto& atlas = m_out.atlas;
            if (e.visuals.empty() || (e.elemType >= FX_ELEM_TYPE_MODEL && e.elemType <= FX_ELEM_TYPE_SOUND) || e.elemType == FX_ELEM_TYPE_RUNNER)
            {
                atlas = {};
                return;
            }

            atlas.behavior = static_cast<char>(e.atlasBehavior);
            atlas.index = static_cast<char>(e.atlasIndex);
            atlas.fps = static_cast<char>(e.atlasFps);
            atlas.loopCount = static_cast<char>(e.atlasLoopCount + 1);
            if (e.visuals[0].atlasUnknown)
            {
                atlas.colIndexBits = static_cast<char>(e.atlasColIndexBits);
                atlas.rowIndexBits = static_cast<char>(e.atlasRowIndexBits);
                atlas.entryCount = static_cast<int16_t>(e.atlasEntryCount);
                return;
            }

            const auto* material = AtlasMaterial();
            const auto rows = material ? material->info.textureAtlasRowCount : 1u;
            const auto columns = material ? material->info.textureAtlasColumnCount : 1u;
            atlas.rowIndexBits = static_cast<char>(IndexBits(rows));
            atlas.colIndexBits = static_cast<char>(IndexBits(columns));
            atlas.entryCount = static_cast<int16_t>(1 << (atlas.colIndexBits + atlas.rowIndexBits));
        }

        void ConvertVelocity()
        {
            const auto& e = m_elem;
            const auto intervals = static_cast<unsigned char>(m_out.velIntervalCount);
            const auto inverse = F(1.0 / (static_cast<double>(intervals) * 1000.0));

            float scales[2][3];
            for (auto graph = 0; graph < 2; graph++)
                for (auto axis = 0; axis < 3; axis++)
                    scales[graph][axis] = F(static_cast<double>(inverse) * e.velGraphs[graph][axis].scale);

            ConvertVelocityFrame(scales, false, 0x1000000);
            ConvertVelocityFrame(scales, true, 0x2000000);

            if (e.velocityFlags)
                m_out.flags = (m_out.flags & ~0x3000000) | ((*e.velocityFlags & 3) << 24);
        }

        static float LengthSquared(const float* v)
        {
            return F((static_cast<double>(v[1]) * v[1] + static_cast<double>(v[0]) * v[0]) + static_cast<double>(v[2]) * v[2]);
        }

        void ConvertVelocityFrame(const float (&scales)[2][3], const bool world, const int frameFlag)
        {
            const auto& e = m_elem;
            const auto useGraph0 = ((e.editorFlags & ED_ABS_VEL_0) != 0) == world;
            const auto useGraph1 = ((e.editorFlags & ED_ABS_VEL_1) != 0) == world;
            const auto rand0 = useGraph0 && (e.editorFlags & ED_USE_RAND_VEL_0);
            const auto rand1 = useGraph1 && (e.editorFlags & ED_USE_RAND_VEL_1);
            const auto backCompat = (e.editorFlags & ED_USE_BACK_COMPAT_VEL) != 0;

            auto threshold = 0.0f;
            if (useGraph0)
                threshold = F(static_cast<double>(LengthSquared(scales[0])) + 0.0);
            if (useGraph1)
                threshold = F(static_cast<double>(LengthSquared(scales[1])) + threshold);
            threshold = F(static_cast<double>(threshold) * VELOCITY_FLAG_SCALE);

            const auto intervals = static_cast<unsigned char>(m_out.velIntervalCount);
            auto flagged = false;
            const FxElemVelStateInFrame* previous = nullptr;
            for (auto i = 0u; i <= intervals; i++)
            {
                const auto time = F(static_cast<double>(i) / static_cast<double>(intervals));
                auto& state = world ? m_out.velSamples[i].world : m_out.velSamples[i].local;
                state = {};

                const auto addGraph = [&state, &e, &scales, time](const int graph, const bool subtractAmplitude)
                {
                    for (auto axis = 0; axis < 3; axis++)
                    {
                        const auto value = F(static_cast<double>(SampleScalar(e.velGraphs[graph][axis].curves[0], time)) * scales[graph][axis]);
                        state.velocity.base[axis] = F(static_cast<double>(state.velocity.base[axis]) + value);
                        if (subtractAmplitude)
                            state.velocity.amplitude[axis] = F(static_cast<double>(state.velocity.amplitude[axis]) - value);
                    }
                };

                const auto addRandom = [&state, &e, &scales, time](const int graph)
                {
                    for (auto axis = 0; axis < 3; axis++)
                    {
                        const auto value = F(static_cast<double>(SampleScalar(e.velGraphs[graph][axis].curves[1], time)) * scales[graph][axis]);
                        state.velocity.amplitude[axis] = F(static_cast<double>(value) + state.velocity.amplitude[axis]);
                    }
                };

                const auto integrate = [&flagged, threshold](const float* current, const float* previousValue, const float* previousTotal, float* total)
                {
                    for (auto axis = 0; axis < 3; axis++)
                    {
                        const auto half = F((static_cast<double>(current[axis]) + previousValue[axis]) * 0.5);
                        total[axis] = F(static_cast<double>(previousTotal[axis]) + half);
                    }

                    if (!flagged && threshold < LengthSquared(total))
                        flagged = true;
                };

                if (useGraph0)
                    addGraph(0, rand0);
                if (useGraph1)
                    addGraph(1, backCompat ? rand0 : rand1);

                if (previous)
                    integrate(state.velocity.base, previous->velocity.base, previous->totalDelta.base, state.totalDelta.base);

                if (rand0)
                    addRandom(0);
                if (rand1)
                    addRandom(1);

                if (previous)
                    integrate(state.velocity.amplitude, previous->velocity.amplitude, previous->totalDelta.amplitude, state.totalDelta.amplitude);

                previous = &state;
            }

            if (flagged)
                m_out.flags |= frameFlag;
        }

        float Channel(const int route, const float time, const float factor, float& amplitude) const
        {
            const auto& e = m_elem;
            const Graph* graph;
            bool random;
            switch (route)
            {
            case ROUTE_SIZE_0:
                graph = &e.sizeGraphs[0];
                random = e.editorFlags & ED_USE_RAND_SIZE_0;
                break;
            case ROUTE_SIZE_1:
                graph = &e.sizeGraphs[1];
                random = e.editorFlags & ED_USE_RAND_SIZE_1;
                break;
            case ROUTE_SCALE:
                graph = &e.scaleGraph;
                random = e.editorFlags & ED_USE_RAND_SCALE;
                break;
            default:
                amplitude = 0.0f;
                return 0.0f;
            }

            const auto scale = F(static_cast<double>(graph->scale) * factor);
            const auto base = F(static_cast<double>(SampleScalar(graph->curves[0], time)) * scale);
            if (random)
            {
                const auto value = F(static_cast<double>(SampleScalar(graph->curves[1], time)) * scale);
                amplitude = F(static_cast<double>(value) - base);
            }
            else
                amplitude = 0.0f;

            return base;
        }

        void Color(const int curveIndex, const int alphaIndex, const float time, unsigned char (&color)[4]) const
        {
            const auto& e = m_elem;
            float rgb[3];
            SampleColor(e.colorGraph.curves[curveIndex], time, rgb);
            for (auto& component : rgb)
                component = F(static_cast<double>(component) * e.colorGraph.scale);
            auto alpha = F(static_cast<double>(SampleScalar(e.alphaGraph.curves[alphaIndex], time)) * e.alphaGraph.scale);
            if (e.editorFlags & ED_MOD_COLOR_BY_ALPHA)
            {
                for (auto& component : rgb)
                    component = F(static_cast<double>(component) * alpha);
                alpha = 1.0f;
            }

            ColorBytes(rgb, alpha, color);
        }

        void ConvertVisualStates()
        {
            const auto& e = m_elem;
            int routing[5];
            Routing(e, routing);

            const auto intervals = static_cast<unsigned char>(m_out.visStateIntervalCount);
            const auto rotationScale = F((static_cast<double>(e.rotGraph.scale) * DEG_TO_RAD) / (static_cast<double>(intervals) * 1000.0));
            const auto randColor = (e.editorFlags & ED_USE_RAND_COLOR) ? 1 : 0;
            const auto randAlpha = (e.editorFlags & ED_USE_RAND_ALPHA) ? 1 : 0;

            for (auto i = 0u; i <= intervals; i++)
            {
                const auto time = F(static_cast<double>(i) / static_cast<double>(intervals));
                auto& sample = m_out.visSamples[i];
                const auto* previous = i ? &m_out.visSamples[i - 1] : nullptr;

                if (routing[0] == ROUTE_RGBA)
                {
                    Color(0, 0, time, sample.base.color);
                    Color(randColor, randAlpha, time, sample.amplitude.color);
                }
                else
                {
                    std::memset(sample.base.color, 0xFF, sizeof(sample.base.color));
                    std::memset(sample.amplitude.color, 0xFF, sizeof(sample.amplitude.color));
                }

                if (routing[4] == ROUTE_ROTATION)
                {
                    const auto delta = F(static_cast<double>(SampleScalar(e.rotGraph.curves[0], time)) * rotationScale);
                    sample.base.rotationDelta = delta;
                    sample.base.rotationTotal = previous ? previous->base.rotationTotal + (previous->base.rotationDelta + delta) / 2.0f : 0.0f;

                    if (e.editorFlags & ED_USE_RAND_ROT_DELTA)
                    {
                        const auto value = F(static_cast<double>(SampleScalar(e.rotGraph.curves[1], time)) * rotationScale);
                        const auto amplitude = F(static_cast<double>(value) - delta);
                        sample.amplitude.rotationDelta = amplitude;
                        sample.amplitude.rotationTotal =
                            previous ? previous->amplitude.rotationTotal + (previous->amplitude.rotationDelta + amplitude) / 2.0f : 0.0f;
                    }
                    else
                    {
                        sample.amplitude.rotationDelta = 0.0f;
                        sample.amplitude.rotationTotal = 0.0f;
                    }
                }
                else
                {
                    sample.base.rotationDelta = 0.0f;
                    sample.base.rotationTotal = 0.0f;
                    sample.amplitude.rotationDelta = 0.0f;
                    sample.amplitude.rotationTotal = 0.0f;
                }

                sample.base.size[0] = Channel(routing[1], time, 0.5f, sample.amplitude.size[0]);
                sample.base.size[1] = Channel(routing[2], time, 0.5f, sample.amplitude.size[1]);
                sample.base.scale = Channel(routing[3], time, 1.0f, sample.amplitude.scale);
            }
        }

        void ConvertVisuals()
        {
            const auto& e = m_elem;
            auto& o = m_out;
            const auto count = e.visuals.size();

            if (e.elemType == FX_ELEM_TYPE_DECAL)
            {
                o.visuals.markArray = count ? m_memory.Alloc<FxElemMarkVisuals>(count) : nullptr;
                for (auto i = 0uz; i < count; i++)
                {
                    o.visuals.markArray[i].materials[0] = e.visuals[i].marks[0];
                    o.visuals.markArray[i].materials[1] = e.visuals[i].marks[1];
                }
                return;
            }

            if (count == 0)
            {
                o.visuals.instance.anonymous = nullptr;
                if (e.elemType == FX_ELEM_TYPE_OMNI_LIGHT || e.elemType == FX_ELEM_TYPE_SPOT_LIGHT)
                    o.visualCount = 1;
                else if (e.elemType == FX_ELEM_TYPE_MODEL)
                    o.flags &= ~0x8000000;
                return;
            }

            auto* visuals = count == 1 ? &o.visuals.instance : m_memory.Alloc<FxElemVisuals>(count);
            if (count > 1)
                o.visuals.array = visuals;

            for (auto i = 0uz; i < count; i++)
            {
                if (e.elemType == FX_ELEM_TYPE_RUNNER)
                    visuals[i].effectDef.name = m_memory.Dup(e.visuals[i].name.c_str());
                else if (e.elemType == FX_ELEM_TYPE_SOUND)
                    visuals[i].soundName = m_memory.Dup(e.visuals[i].name.c_str());
                else
                    visuals[i].anonymous = e.visuals[i].asset;
            }
        }

        void ConvertTrail()
        {
            const auto& e = m_elem;
            auto* trail = m_memory.Alloc<FxTrailDef>();
            m_out.extended.trailDef = trail;

            const auto indCount = e.trailInds.size();
            std::vector<FxTrailVertex> expanded(indCount);

            const auto edgeNormal = [&e](const size_t pair)
            {
                const auto& a = e.trailVerts[e.trailInds[pair]];
                const auto& b = e.trailVerts[e.trailInds[pair + 1]];
                float normal[2]{F(static_cast<double>(a.pos[1]) - b.pos[1]), F(static_cast<double>(b.pos[0]) - a.pos[0])};
                Normalize2(normal);
                return std::pair{normal[0], normal[1]};
            };

            auto out = 0uz;
            for (auto pair = 0uz; pair + 1 < indCount; pair += 2)
            {
                const auto [nx, ny] = edgeNormal(pair);
                for (auto end = 0uz; end < 2; end++)
                {
                    const auto& vertex = e.trailVerts[e.trailInds[pair + end]];
                    float sum[2]{0.0f, 0.0f};
                    for (auto other = 0uz; other + 1 < indCount; other += 2)
                    {
                        if (Distance2(e.trailVerts[e.trailInds[other]].pos, vertex.pos) > TRAIL_WELD_DIST
                            && Distance2(e.trailVerts[e.trailInds[other + 1]].pos, vertex.pos) > TRAIL_WELD_DIST)
                            continue;

                        const auto [ox, oy] = edgeNormal(other);
                        const auto dot = F(static_cast<double>(oy) * ny + static_cast<double>(ox) * nx);
                        if (dot <= 0.0f)
                            continue;

                        sum[0] = F(static_cast<double>(ox) + sum[0]);
                        sum[1] = F(static_cast<double>(oy) + sum[1]);
                    }

                    Normalize2(sum);
                    auto& expandedVertex = expanded[out++];
                    expandedVertex.pos[0] = vertex.pos[0];
                    expandedVertex.pos[1] = vertex.pos[1];
                    expandedVertex.normal[0] = sum[0];
                    expandedVertex.normal[1] = sum[1];
                    expandedVertex.texCoord = vertex.texCoord;
                }
            }

            std::vector<FxTrailVertex> verts;
            std::vector<uint16_t> inds;
            for (auto i = 0uz; i < out; i++)
            {
                const auto& vertex = expanded[i];
                auto match = 0uz;
                for (; match < verts.size(); match++)
                {
                    const auto& candidate = verts[match];
                    if (!(Distance2(vertex.pos, candidate.pos) <= TRAIL_WELD_DIST))
                        continue;
                    if (!(std::fabs(F(static_cast<double>(vertex.texCoord) - candidate.texCoord)) <= TRAIL_WELD_DIST))
                        continue;

                    const auto dot =
                        F(static_cast<double>(vertex.normal[1]) * candidate.normal[1] + static_cast<double>(vertex.normal[0]) * candidate.normal[0]);
                    if (!(dot < TRAIL_WELD_DOT))
                        break;
                }

                if (match == verts.size())
                    verts.emplace_back(vertex);
                inds.emplace_back(static_cast<uint16_t>(match));
            }

            trail->vertCount = static_cast<int>(verts.size());
            trail->verts = verts.empty() ? nullptr : m_memory.Alloc<FxTrailVertex>(verts.size());
            std::ranges::copy(verts, trail->verts);
            trail->indCount = static_cast<int>(inds.size());
            trail->inds = inds.empty() ? nullptr : m_memory.Alloc<uint16_t>(inds.size());
            std::ranges::copy(inds, trail->inds);

            const auto inverse = [](const int value)
            {
                return value ? F(1.0 / static_cast<double>(value)) : 0.0f;
            };
            trail->invSplitDist = inverse(e.trailSplitDist);
            trail->invSplitArcDist = e.trailSplitArcDist ? F(1.0 / (static_cast<double>(e.trailSplitArcDist) * std::numbers::pi / 180.0)) : 0.0f;
            trail->invSplitTime = inverse(e.trailSplitTime);
            trail->scrollTimeMsec = static_cast<int>(static_cast<double>(e.trailScrollTime) * 1000.0);
            trail->repeatDist = e.trailRepeatDist;
        }

        void ConvertSparkFountain()
        {
            const auto& e = m_elem;
            auto* spark = m_memory.Alloc<FxSparkFountainDef>();
            m_out.extended.sparkFountainDef = spark;
            spark->gravity = e.sparkFountainGravity;
            spark->bounceFrac = e.sparkFountainBounceFrac;
            spark->bounceRand = e.sparkFountainBounceRand;
            spark->sparkSpacing = e.sparkFountainSparkSpacing;
            spark->sparkLength = e.sparkFountainSparkLength;
            spark->sparkCount = e.sparkFountainSparkCount;
            spark->loopTime = e.sparkFountainLoopTime;
            spark->velMin = e.sparkFountainVelMin;
            spark->velMax = e.sparkFountainVelMax;
            spark->velConeFrac = F(static_cast<double>(e.sparkFountainVelConeAngle) * VEL_CONE_ANGLE_TO_FRAC);
            spark->restSpeed = e.sparkFountainRestSpeed;
            spark->boostTime = e.sparkFountainBoostTime;
            spark->boostFactor = e.sparkFountainBoostFactor;
        }

        const Elem& m_elem;
        FxElemDef& m_out;
        MemoryManager& m_memory;
    };

    void CopyEmittedElem(const FxElemDef& source, FxElemDef& out, MemoryManager& memory)
    {
        out = source;
        if ((out.flags & 0xC0) == 0x40)
            out.flags &= ~0xC0;

        const auto velCount = static_cast<unsigned char>(source.velIntervalCount) + 1u;
        out.velSamples = memory.Alloc<FxElemVelStateSample>(velCount);
        std::copy_n(source.velSamples, velCount, out.velSamples);

        if (source.visSamples)
        {
            const auto visCount = static_cast<unsigned char>(source.visStateIntervalCount) + 1u;
            out.visSamples = memory.Alloc<FxElemVisStateSample>(visCount);
            std::copy_n(source.visSamples, visCount, out.visSamples);
        }

        const auto visualCount = static_cast<unsigned char>(source.visualCount);
        if (static_cast<unsigned char>(source.elemType) == FX_ELEM_TYPE_DECAL)
        {
            out.visuals.markArray = memory.Alloc<FxElemMarkVisuals>(visualCount);
            if (visualCount > 1)
                std::memcpy(out.visuals.markArray, source.visuals.markArray, visualCount * sizeof(void*));
        }
        else if (visualCount > 1)
        {
            out.visuals.array = memory.Alloc<FxElemVisuals>(visualCount);
            std::copy_n(source.visuals.array, visualCount, out.visuals.array);
        }

        const auto elemType = static_cast<unsigned char>(source.elemType);
        if (elemType == FX_ELEM_TYPE_TRAIL && source.extended.trailDef)
        {
            const auto& trail = *source.extended.trailDef;
            auto* copy = memory.Alloc<FxTrailDef>();
            *copy = trail;
            copy->verts = trail.vertCount ? memory.Alloc<FxTrailVertex>(trail.vertCount) : nullptr;
            std::copy_n(trail.verts, trail.vertCount, copy->verts);
            copy->inds = trail.indCount ? memory.Alloc<uint16_t>(trail.indCount) : nullptr;
            std::copy_n(trail.inds, trail.indCount, copy->inds);
            out.extended.trailDef = copy;
        }
        else if (elemType == FX_ELEM_TYPE_SPARK_FOUNTAIN && source.extended.sparkFountainDef)
        {
            auto* copy = memory.Alloc<FxSparkFountainDef>();
            *copy = *source.extended.sparkFountainDef;
            out.extended.sparkFountainDef = copy;
        }
        else if (elemType == FX_ELEM_TYPE_SPOT_LIGHT && source.extended.spotLightDef)
        {
            auto* copy = memory.Alloc<FxSpotLightDef>();
            *copy = *source.extended.spotLightDef;
            out.extended.spotLightDef = copy;
        }
    }

    size_t RuntimeElemSize(const FxElemDef& elem)
    {
        auto size = sizeof(FxElemDef);
        if (elem.velSamples)
            size += (static_cast<size_t>(static_cast<unsigned char>(elem.velIntervalCount)) + 1u) * sizeof(FxElemVelStateSample);
        if (elem.visSamples)
            size += (static_cast<size_t>(static_cast<unsigned char>(elem.visStateIntervalCount)) + 1u) * sizeof(FxElemVisStateSample);

        const auto elemType = static_cast<unsigned char>(elem.elemType);
        const auto visualCount = static_cast<size_t>(static_cast<unsigned char>(elem.visualCount));
        if (elemType == FX_ELEM_TYPE_DECAL)
            size += visualCount * sizeof(FxElemMarkVisuals);
        else if (visualCount > 1u)
            size += visualCount * sizeof(FxElemVisuals);

        if (elemType == FX_ELEM_TYPE_SPARK_FOUNTAIN && elem.extended.sparkFountainDef)
            size += sizeof(FxSparkFountainDef);
        if (elemType == FX_ELEM_TYPE_SPOT_LIGHT && elem.extended.spotLightDef)
            size += sizeof(FxSpotLightDef);
        if (elemType == FX_ELEM_TYPE_TRAIL && elem.extended.trailDef)
            size += sizeof(FxTrailDef) + static_cast<size_t>(elem.extended.trailDef->indCount) * (sizeof(FxTrailVertex) + sizeof(uint16_t));

        return size;
    }
} // namespace

namespace IW5::efx
{
    void InitDefaultElem(Elem& elem, const int version)
    {
        elem = {};
        if (version < 2)
            elem.editorFlags = ED_USE_BACK_COMPAT_VEL;

        const auto zeroCurve = [](Curve& curve, const int dimensions)
        {
            curve.dimensions = dimensions;
            curve.keys.assign(static_cast<size_t>(2 * (dimensions + 1)), 0.0f);
            curve.keys[static_cast<size_t>(dimensions + 1)] = 1.0f;
        };

        for (auto& graphs : elem.velGraphs)
            for (auto& graph : graphs)
                for (auto& curve : graph.curves)
                    zeroCurve(curve, 1);
        for (auto* graph : {&elem.rotGraph, &elem.sizeGraphs[0], &elem.sizeGraphs[1], &elem.scaleGraph, &elem.alphaGraph})
            for (auto& curve : graph->curves)
                zeroCurve(curve, 1);
        for (auto& curve : elem.colorGraph.curves)
            zeroCurve(curve, 3);
        elem.colorGraph.scale = 1.0f;
        elem.alphaGraph.scale = 1.0f;
    }

    bool Parse(std::istream& stream, Effect& effect, std::string& error)
    {
        std::ostringstream text;
        text << stream.rdbuf();
        Tokenizer tokenizer(text.str());

        try
        {
            Parser(tokenizer).Parse(effect);
        }
        catch (const ParseError& e)
        {
            error = e.what();
            return false;
        }

        return true;
    }

    void Write(std::ostream& stream, const Effect& effect)
    {
        Writer(stream).Write(effect);
    }

    int EffectTotalSize(const FxEffectDef& effect)
    {
        auto size = sizeof(FxEffectDef) + (effect.name ? std::strlen(effect.name) + 1u : 0u);
        const auto count = effect.elemDefCountLooping + effect.elemDefCountOneShot + effect.elemDefCountEmission;
        for (auto i = 0; i < count; i++)
            size += RuntimeElemSize(effect.elemDefs[i]);

        return static_cast<int>(size);
    }

    void VisualRouting(const Elem& elem, int (&routing)[5])
    {
        Routing(elem, routing);
    }

    std::string MarkMaterialName(const char* prefix, const std::string& visualName)
    {
        return std::format("{}/{}", prefix, visualName == "$default" ? "$default3d" : visualName);
    }

    std::string VisualMaterialName(const std::string& visualName)
    {
        return visualName == "$default" ? "$default3d" : visualName;
    }

    float SampleCurve(const Curve& curve, const float time)
    {
        return SampleScalar(curve, time);
    }

    int VelStateCount(const Elem& elem)
    {
        std::vector<const Curve*> curves;
        for (const auto& graphs : elem.velGraphs)
            for (const auto& graph : graphs)
                for (const auto& curve : graph.curves)
                    curves.emplace_back(&curve);

        return SampleCount(curves, MaxSampleIntervals(elem));
    }

    std::vector<const Curve*> VisStateCurves(const Elem& elem)
    {
        int routing[5];
        Routing(elem, routing);

        std::vector<const Curve*> curves;
        for (const auto route : routing)
        {
            switch (route)
            {
            case ROUTE_RGBA:
                curves.emplace_back(&elem.colorGraph.curves[0]);
                if (elem.editorFlags & ED_USE_RAND_COLOR)
                    curves.emplace_back(&elem.colorGraph.curves[1]);
                curves.emplace_back(&elem.alphaGraph.curves[0]);
                if (elem.editorFlags & ED_USE_RAND_ALPHA)
                    curves.emplace_back(&elem.alphaGraph.curves[1]);
                break;
            case ROUTE_SIZE_0:
                curves.emplace_back(&elem.sizeGraphs[0].curves[0]);
                if (elem.editorFlags & ED_USE_RAND_SIZE_0)
                    curves.emplace_back(&elem.sizeGraphs[0].curves[1]);
                break;
            case ROUTE_SIZE_1:
                curves.emplace_back(&elem.sizeGraphs[1].curves[0]);
                if (elem.editorFlags & ED_USE_RAND_SIZE_1)
                    curves.emplace_back(&elem.sizeGraphs[1].curves[1]);
                break;
            case ROUTE_SCALE:
                curves.emplace_back(&elem.scaleGraph.curves[0]);
                if (elem.editorFlags & ED_USE_RAND_SCALE)
                    curves.emplace_back(&elem.scaleGraph.curves[1]);
                break;
            case ROUTE_ROTATION:
                curves.emplace_back(&elem.rotGraph.curves[0]);
                if (elem.editorFlags & ED_USE_RAND_ROT_DELTA)
                    curves.emplace_back(&elem.rotGraph.curves[1]);
                break;
            default:
                break;
            }
        }

        return curves;
    }

    int VisStateCount(const Elem& elem)
    {
        const auto curves = VisStateCurves(elem);
        if (curves.empty())
            return 0;

        return SampleCount(curves, MaxSampleIntervals(elem));
    }

    float CurveErrorAt(const Curve& curve, const int intervals)
    {
        return CurveError(curve, intervals, FLT_MAX);
    }

    int SampleCountOf(const std::vector<const Curve*>& curves, const int maxIntervals)
    {
        return SampleCount(curves, maxIntervals);
    }

    int MaxIntervals(const Elem& elem)
    {
        return MaxSampleIntervals(elem);
    }

    void ConvertElem(const Elem& elem, const int velStateCount, const int visStateCount, FxElemDef& out, MemoryManager& memory)
    {
        ElemConverter(elem, out, memory).Convert(velStateCount, visStateCount);
    }

    void Convert(const Effect& effect, const char* name, FxEffectDef& out, MemoryManager& memory, const EmittedEffectLookup& lookupEmitted)
    {
        out = {};
        out.name = name;
        out.occlusionQueryDepthBias = effect.occlusionQueryDepthBias;
        out.occlusionQueryFadeIn = effect.occlusionQueryFadeIn;
        out.occlusionQueryFadeOut = effect.occlusionQueryFadeOut;
        out.occlusionQueryScaleRange = effect.occlusionQueryScaleRange;

        std::vector<const Elem*> looping;
        std::vector<const Elem*> oneShot;
        for (const auto& elem : effect.elems)
        {
            const auto state = elem.editorFlags & (ED_LOOPING | ED_DISABLED);
            if (state == ED_LOOPING)
                looping.emplace_back(&elem);
            else if (state == 0u)
                oneShot.emplace_back(&elem);
        }

        std::vector<const FxEffectDef*> emitted;
        for (auto i = 0uz; i < effect.elems.size(); i++)
        {
            const auto& emission = effect.elems[i].emission;
            if (emission.empty())
                continue;

            const auto first = std::ranges::find_if(effect.elems,
                                                    [&emission](const Elem& other)
                                                    {
                                                        return other.emission == emission;
                                                    });
            if (static_cast<size_t>(std::distance(effect.elems.begin(), first)) != i)
                continue;

            const auto* source = lookupEmitted ? lookupEmitted(emission) : nullptr;
            if (source && source->elemDefCountOneShot)
                emitted.emplace_back(source);
        }

        auto emissionCount = 0;
        for (const auto* source : emitted)
            emissionCount += source->elemDefCountOneShot;

        out.elemDefCountLooping = static_cast<int>(looping.size());
        out.elemDefCountOneShot = static_cast<int>(oneShot.size());
        out.elemDefCountEmission = emissionCount;

        const auto total = looping.size() + oneShot.size() + static_cast<size_t>(emissionCount);
        out.elemDefs = total ? memory.Alloc<FxElemDef>(total) : nullptr;

        auto* elemDef = out.elemDefs;
        for (const auto* elems : {&looping, &oneShot})
        {
            for (const auto* elem : *elems)
                ConvertElem(*elem, VelStateCount(*elem), VisStateCount(*elem), *elemDef++, memory);
        }

        for (const auto* source : emitted)
        {
            for (auto i = 0; i < source->elemDefCountOneShot; i++)
                CopyEmittedElem(source->elemDefs[source->elemDefCountLooping + i], *elemDef++, memory);
        }

        out.totalSize = EffectTotalSize(out);

        auto loopingLife = 0.0;
        for (auto i = 0; i < out.elemDefCountLooping; i++)
        {
            const auto& spawn = out.elemDefs[i].spawn.looping;
            const auto intervals = static_cast<float>(std::max(spawn.count - 1, 0));
            loopingLife = std::max(loopingLife, static_cast<double>(intervals) * spawn.intervalMsec);
        }
        out.msecLoopingLife = static_cast<int>(std::min(loopingLife, static_cast<double>(INT32_MAX)));

        for (auto i = 0uz; i < total; i++)
        {
            if (out.elemDefs[i].lightingFrac != 0)
            {
                out.flags = 1;
                break;
            }
        }

        if (effect.effectFlags)
            out.flags = *effect.effectFlags;
    }
} // namespace IW5::efx
