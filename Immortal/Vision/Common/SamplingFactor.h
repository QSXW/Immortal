#pragma once

#include "Format.h"

namespace Immortal
{

struct SamplingFactor
{
	static constexpr size_t kMaxSublayer = 4;

	SamplingFactor(uint32_t x = 0, uint32_t y = 0) :
        x{ x },
        y{ y }
    {

    }

    SamplingFactor(Format::ValueType format)
    {
        switch (format)
        {
        case Format::YUV444P:
        case Format::YUV444P10:
        case Format::YUV444P10MSB:
        case Format::YUV444P12MSB:
            x = 0;
            y = 0;
            break;

        case Format::YUV422P:
        case Format::YUV422P10:
            x = 1;
            y = 0;
            break;

        case Format::YUV420P:
		case Format::YUVA420P:
		case Format::YUV420P10:
        case Format::NV12:
        case Format::P010:
            x = 1;
            y = 1;
			break;

        default:
            break;
        }
    }

    uint32_t x = 0;
    uint32_t y = 0;
};

static inline void GetSamplingFactor(Format::ValueType format, SamplingFactor *factors)
{
	switch (format)
	{
		case Format::YUV444P:
		case Format::YUV444P10:
		case Format::YUV444P10MSB:
		case Format::YUV444P12:
		case Format::YUV444P12MSB:
		case Format::YUV444P16:
			factors[0] = {};
			factors[1] = {};
			factors[2] = {};
			break;

		case Format::YUV422P:
		case Format::YUV422P10:
		case Format::YUV422P12:
		case Format::YUV422P16:
		case Format::P210:
		case Format::P212:
        case Format::P216:
        case Format::NV16:
            factors[0] = {};
            factors[1] = { 1, 0 };
            factors[2] = { 1, 0 };
            break;

        case Format::NV24:
            factors[0] = {};
            factors[1] = {};
            factors[2] = {};
            break;

		case Format::YUV420P:
		case Format::YUVA420P:
		case Format::YUV420P10:
		case Format::YUV420P12:
		case Format::YUV420P16:
		case Format::NV12:
		case Format::P010:
		case Format::P012:
		case Format::P016:
			factors[0] = {};
			factors[1] = { 1, 1 };
			factors[2] = { 1, 1 };
			factors[3] = {};
			break;

		case Format::P410:
		case Format::P412:
		case Format::P416:
			factors[0] = {};
			factors[1] = {};
			factors[2] = {};
			break;
		case Format::Y210:
		case Format::Y216:
			factors[0] = { 1, 0 };
			break;

		default:
			factors[0] = {0,0};
			break;
	}
}

}
