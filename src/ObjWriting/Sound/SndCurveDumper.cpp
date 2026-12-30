#include "SndCurveDumper.h"

#include <cassert>
#include <charconv>
#include <format>
#include <string>

namespace
{
    std::string FormatValue(const float value, const size_t minPrecision)
    {
        for (auto precision = minPrecision;; precision++)
        {
            auto text = std::format("{:.{}f}", value, precision);

            auto parsed = 0.0;
            std::from_chars(text.data(), text.data() + text.size(), parsed);
            if (static_cast<float>(parsed) == value || precision >= 60u)
                return text;
        }
    }
} // namespace

SndCurveDumper::SndCurveDumper(std::ostream& stream)
    : SndCurveDumper(stream, DEFAULT_PRECISION)
{
}

SndCurveDumper::SndCurveDumper(std::ostream& stream, const size_t precision)
    : AbstractTextDumper(stream),
      m_precision(precision),
      m_current_knot(0u),
      m_total_knots(0u)
{
}

void SndCurveDumper::Init(const size_t totalKnots)
{
    m_total_knots = totalKnots;
    m_current_knot = 0;

    m_stream << "SNDCURVE\n\n";
    m_stream << totalKnots;
}

void SndCurveDumper::WriteKnot(const float x, const float y)
{
    assert(m_current_knot < m_total_knots);

    m_stream << "\n" << FormatValue(x, m_precision) << " " << FormatValue(y, m_precision);

    m_current_knot++;
}

void SndCurveDumper::WriteKnot(const double x, const double y)
{
    assert(m_current_knot < m_total_knots);

    m_stream << x << " " << y << "\n";

    m_current_knot++;
}
