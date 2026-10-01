#include "DolbyVision.h"

#if HAVE_FFMPEG
extern "C"
{
#include <libavutil/dovi_meta.h>
#include <libavutil/frame.h>
#include <libavutil/mathematics.h>
#include <libavutil/mastering_display_metadata.h>
}
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

#if defined(MONTAGE_HAVE_LIBDOVI_API_V3)
#include <libdovi/rpu_parser.h>
#define MONTAGE_DOVI_PARSER 1
#endif

namespace Immortal::Vision
{

#if HAVE_FFMPEG
namespace
{

static float RationalToFloat(const AVRational &value)
{
    return value.den ? static_cast<float>(value.num) / static_cast<float>(value.den) : 0.0f;
}

static float Pow2Scale(uint8_t exponent)
{
    return std::ldexp(1.0f, -static_cast<int>(exponent));
}

static float CodeValueScale(uint8_t bitDepth)
{
    if (bitDepth < 1 || bitDepth > 30)
    {
        return 1.0f;
    }
    return 1.0f / static_cast<float>((uint64_t{ 1 } << bitDepth) - 1u);
}

static uint8_t GuessProfile(const AVDOVIRpuDataHeader &header)
{
    // Mirrors FFmpeg's public RPU profile inference without depending on its
    // internal dovi_rpu.h API. A dvcC record remains authoritative whenever
    // one is available.
    if (header.vdr_rpu_profile == 0)
    {
        return header.bl_video_full_range_flag ? 5 : 0;
    }
    if (header.vdr_rpu_profile == 1)
    {
        if (header.el_spatial_resampling_filter_flag && !header.disable_residual_flag)
        {
            return header.vdr_bit_depth == 12 ? 7 : 4;
        }
        return 8;
    }
    return 0;
}

static bool FitsSideData(size_t offset, size_t length, size_t size)
{
    return offset <= size && length <= size - offset;
}

static bool FitsMetadataPayload(size_t offset, size_t length, size_t size)
{
    return offset >= sizeof(AVDOVIMetadata) && FitsSideData(offset, length, size);
}

static bool ValidateMetadataSideData(
    const AVFrameSideData *sideData,
    const AVDOVIMetadata **metadata)
{
    if (!sideData || !sideData->data || sideData->size < sizeof(AVDOVIMetadata))
    {
        return false;
    }

    const auto *source = reinterpret_cast<const AVDOVIMetadata *>(sideData->data);
    if (source->num_ext_blocks < 0 || source->num_ext_blocks > AV_DOVI_MAX_EXT_BLOCKS)
    {
        return false;
    }

    if (!FitsMetadataPayload(source->header_offset, sizeof(AVDOVIRpuDataHeader), sideData->size) ||
        !FitsMetadataPayload(source->mapping_offset, sizeof(AVDOVIDataMapping), sideData->size) ||
        !FitsMetadataPayload(source->color_offset, sizeof(AVDOVIColorMetadata), sideData->size))
    {
        return false;
    }

    if (source->num_ext_blocks > 0)
    {
        // AVDOVIDmData is explicitly variable-size ABI. Validate the level
        // byte and array bounds here, then validate each level's payload
        // before reading it in CopyMetadata.
        if (source->ext_block_offset < sizeof(AVDOVIMetadata) ||
            source->ext_block_offset > sideData->size ||
            source->ext_block_size < sizeof(uint8_t) ||
            source->ext_block_size > (sideData->size - source->ext_block_offset) /
                static_cast<size_t>(source->num_ext_blocks))
        {
            return false;
        }
    }

    *metadata = source;
    return true;
}

static void CopyCurve(
    DolbyVisionReshapingComponent &destination,
    const AVDOVIReshapingCurve &source,
    const AVDOVIRpuDataHeader &header)
{
    destination = {};
    destination.numPivots = std::clamp<uint32_t>(source.num_pivots, 0, 9);
    const float pivotScale = CodeValueScale(header.bl_bit_depth);
    const float coefficientScale = Pow2Scale(header.coef_log2_denom);

    for (uint32_t i = 0; i < destination.numPivots; ++i)
    {
        destination.pivots[i] = source.pivots[i] * pivotScale;
    }

    const uint32_t pieces = std::min<uint32_t>(destination.numPivots > 0 ? destination.numPivots - 1 : 0, 8);
    for (uint32_t i = 0; i < pieces; ++i)
    {
        destination.method[i] = static_cast<uint8_t>(source.mapping_idc[i]);
        if (source.mapping_idc[i] == AV_DOVI_MAPPING_POLYNOMIAL)
        {
			destination.polyOrder[i] = std::min<uint8_t>(source.poly_order[i], 2);
            for (uint32_t k = 0; k < 3; ++k)
            {
				destination.polyCoeffs[i][k] = k <= destination.polyOrder[i]
					? source.poly_coef[i][k] * coefficientScale
					: 0.0f;
            }
        }
        else if (source.mapping_idc[i] == AV_DOVI_MAPPING_MMR)
        {
            destination.mmrOrder[i] = std::clamp<uint8_t>(source.mmr_order[i], 1, 3);
            destination.mmrConstant[i] = source.mmr_constant[i] * coefficientScale;
            for (uint32_t order = 0; order < destination.mmrOrder[i]; ++order)
            {
                for (uint32_t k = 0; k < 7; ++k)
                {
                    destination.mmrCoeffs[i][order][k] = source.mmr_coef[i][order][k] * coefficientScale;
                }
            }
        }
    }
}

static void CopyMetadata(
    DolbyVisionMetadataProperty &destination,
    const AVDOVIMetadata &source)
{
    const AVDOVIRpuDataHeader *header = av_dovi_get_header(&source);
    const AVDOVIDataMapping *mapping = av_dovi_get_mapping(&source);
    const AVDOVIColorMetadata *color = av_dovi_get_color(&source);
    if (!header || !mapping || !color)
    {
        return;
    }

    destination.valid = true;
    destination.rpuPresent = true;
    if (destination.profile == 0)
    {
        destination.profile = GuessProfile(*header);
    }
    destination.blBitDepth = header->bl_bit_depth;
    destination.elBitDepth = header->el_bit_depth;
    destination.vdrBitDepth = header->vdr_bit_depth;
    destination.blPresent = header->bl_bit_depth > 0;
	// RPU EL bit depth describes the RPU syntax, not whether this stream
	// carries an enhancement layer. Keep the dvcC presence flag copied before
	// this call as the authoritative EL indicator.
	const bool nlqMethod = mapping->nlq_method_idc == AV_DOVI_NLQ_LINEAR_DZ;
	const bool validElBitDepth = header->el_bit_depth > 0 && header->el_bit_depth <= 30;
	bool nonTrivialNlq = false;
	if (nlqMethod && header->coef_log2_denom < 63)
	{
		const uint64_t vdrInMax = uint64_t{ 1 } << header->coef_log2_denom;
		for (const AVDOVINLQParams &nlq : mapping->nlq)
		{
			nonTrivialNlq = nonTrivialNlq ||
				nlq.nlq_offset != 0 ||
				nlq.vdr_in_max != vdrInMax ||
				nlq.linear_deadzone_slope != 0 ||
				nlq.linear_deadzone_threshold != 0;
		}
	}
	destination.nlqActive = destination.elPresent && !header->disable_residual_flag &&
		nlqMethod && nonTrivialNlq && validElBitDepth;
    destination.sceneRefresh = color->scene_refresh_flag != 0;

    for (int i = 0; i < 9; ++i)
    {
        destination.yccToRgb[i / 3][i % 3] = RationalToFloat(color->ycc_to_rgb_matrix[i]);
        destination.rgbToLms[i / 3][i % 3] = RationalToFloat(color->rgb_to_lms_matrix[i]);
    }
    for (int i = 0; i < 3; ++i)
    {
        destination.yccToRgbOffset[i] = RationalToFloat(color->ycc_to_rgb_offset[i]);
    }
    destination.hasSourceLuminance = true;
    destination.sourceMinPq = color->source_min_pq / 4095.0f;
    destination.sourceMaxPq = color->source_max_pq / 4095.0f;

    for (int component = 0; component < 3; ++component)
    {
        CopyCurve(destination.components[component], mapping->curves[component], *header);
    }

    if (nlqMethod && header->coef_log2_denom < 63 && validElBitDepth)
    {
        const float elScale = CodeValueScale(header->el_bit_depth);
        const float coefficientScale = Pow2Scale(header->coef_log2_denom);
        const float slopeScale = static_cast<float>((uint64_t{ 1 } << header->el_bit_depth) - 1u) * coefficientScale;
        for (int component = 0; component < 3; ++component)
        {
            const AVDOVINLQParams &sourceNlq = mapping->nlq[component];
            destination.nlqOffset[component] = sourceNlq.nlq_offset * elScale;
            destination.nlqSlope[component] = sourceNlq.linear_deadzone_slope * slopeScale;
            destination.nlqThreshold[component] =
                (sourceNlq.linear_deadzone_threshold - 0.5f * sourceNlq.linear_deadzone_slope) * coefficientScale;
        }
    }

    for (int i = 0; i < source.num_ext_blocks; ++i)
    {
        const AVDOVIDmData *extension = av_dovi_get_ext(&source, i);
        if (!extension)
        {
            continue;
        }
        const bool hasLevel6Payload = source.ext_block_size >=
            offsetof(AVDOVIDmData, l6) + sizeof(AVDOVIDmLevel6);
        const bool hasLevel9Payload = source.ext_block_size >=
            offsetof(AVDOVIDmData, l9) + sizeof(AVDOVIDmLevel9);
        if (extension->level == 6 && hasLevel6Payload)
        {
            destination.hasStaticHdr = true;
            destination.masteringMaxLuminance = static_cast<float>(extension->l6.max_luminance);
            // Dolby Vision level 6 stores the minimum in 1/10000-nit units;
            // the maximum is expressed directly in nits.
            destination.masteringMinLuminance =
                static_cast<float>(extension->l6.min_luminance) / 10000.0f;
            destination.maxCLL = extension->l6.max_cll;
            destination.maxFALL = extension->l6.max_fall;
        }
        else if (extension->level == 9 && hasLevel9Payload)
        {
            const AVColorPrimariesDesc &display = extension->l9.source_display_primaries;
            const AVRational primaries[3][2] = {
                { display.prim.r.x, display.prim.r.y },
                { display.prim.g.x, display.prim.g.y },
                { display.prim.b.x, display.prim.b.y },
            };
            const AVRational whitePoint[2] = { display.wp.x, display.wp.y };
            bool valid = true;
            for (const auto &primary : primaries)
            {
                valid = valid && primary[0].den != 0 && primary[1].den != 0;
            }
            valid = valid && whitePoint[0].den != 0 && whitePoint[1].den != 0;
            if (valid)
            {
                destination.hasMasteringPrimaries = true;
                for (int primary = 0; primary < 3; ++primary)
                {
                    destination.masteringPrimaries[primary][0] = RationalToFloat(primaries[primary][0]);
                    destination.masteringPrimaries[primary][1] = RationalToFloat(primaries[primary][1]);
                }
                destination.masteringWhitePoint[0] = RationalToFloat(whitePoint[0]);
                destination.masteringWhitePoint[1] = RationalToFloat(whitePoint[1]);
            }
        }
    }
}

static void CopyOptionalConfiguration(
    DolbyVisionMetadataProperty &destination,
    const AVDOVIDecoderConfigurationRecord *configuration)
{
    if (!configuration)
    {
        return;
    }
    if (configuration->dv_profile != 0)
    {
        destination.profile = configuration->dv_profile;
    }
    destination.rpuPresent = destination.rpuPresent || configuration->rpu_present_flag != 0;
    destination.blPresent = configuration->bl_present_flag != 0;
    destination.elPresent = configuration->el_present_flag != 0;
}

#if defined(MONTAGE_DOVI_PARSER)
static float LibdoviCoefficientScale(uint64_t exponent)
{
    return exponent <= 62 ? std::ldexp(1.0f, -static_cast<int>(exponent)) : 0.0f;
}

static float LibdoviFloatCoefficient(uint64_t value)
{
    if (value > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()))
    {
        return 0.0f;
    }
    const uint32_t bits = static_cast<uint32_t>(value);
    float result = 0.0f;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

static const DoviU64Data *LibdoviData2DAt(const DoviU64Data2D &data, size_t index)
{
    return data.list && index < data.len ? data.list[index] : nullptr;
}

static const DoviI64Data *LibdoviData2DAt(const DoviI64Data2D &data, size_t index)
{
    return data.list && index < data.len ? data.list[index] : nullptr;
}

static const DoviU64Data2D *LibdoviData3DAt(const DoviU64Data3D &data, size_t index)
{
    return data.list && index < data.len ? data.list[index] : nullptr;
}

static const DoviI64Data2D *LibdoviData3DAt(const DoviI64Data3D &data, size_t index)
{
    return data.list && index < data.len ? data.list[index] : nullptr;
}

static float LibdoviSignedCoefficient(
    const DoviI64Data *integer,
    const DoviU64Data *fraction,
    size_t index,
    uint8_t coefficientDataType,
    uint64_t denominator)
{
    if (!fraction || !fraction->data || index >= fraction->len)
    {
        return 0.0f;
    }

    if (coefficientDataType == 1)
    {
        // libdovi stores floating coefficients as the raw IEEE-754 bits in
        // the 32-bit fractional field; coefficient_log2_denom is zero for
        // this representation.
        return LibdoviFloatCoefficient(fraction->data[index]);
    }

    const float fractional = static_cast<float>(fraction->data[index]) *
        LibdoviCoefficientScale(denominator);
    const float integral = integer && integer->data && index < integer->len
        ? static_cast<float>(integer->data[index])
        : 0.0f;
    return integral + fractional;
}

static float LibdoviUnsignedCoefficient(
    uint64_t integer,
    uint64_t fraction,
    uint8_t coefficientDataType,
    uint64_t denominator)
{
    if (coefficientDataType == 1)
    {
        return LibdoviFloatCoefficient(fraction);
    }

    // Fixed coefficients expose integer and fractional parts separately.
    const float integral = static_cast<float>(integer);
    return integral + static_cast<float>(fraction) * LibdoviCoefficientScale(denominator);
}

static bool CopyRawRpuMapping(
    DolbyVisionMetadataProperty &destination,
    const DoviRpuDataHeader &header,
    const DoviRpuDataMapping *mapping)
{
    const uint64_t denominator = header.coefficient_data_type == 0
        ? header.coefficient_log2_denom
        : 32;
    if (!mapping || destination.blBitDepth < 1 || header.coefficient_data_type > 1 ||
        denominator > 62)
    {
        return false;
    }

    const float pivotScale = CodeValueScale(destination.blBitDepth);
    for (uint32_t component = 0; component < 3; ++component)
    {
        const DoviReshapingCurve &source = mapping->curves[component];
        if (source.num_pivots_minus2 > 7 || !source.pivots.data)
        {
            return false;
        }

        DolbyVisionReshapingComponent &target = destination.components[component];
        target = {};
        const size_t pivotCount = static_cast<size_t>(source.num_pivots_minus2) + 2;
        if (source.pivots.len != pivotCount)
        {
            return false;
        }
        target.numPivots = static_cast<uint32_t>(pivotCount);
        for (uint32_t pivot = 0; pivot < target.numPivots; ++pivot)
        {
            target.pivots[pivot] = source.pivots.data[pivot] * pivotScale;
        }

        const uint32_t pieces = target.numPivots - 1;
        if (source.mapping_idc == 0)
        {
            const DoviPolynomialCurve *polynomial = source.polynomial;
            if (!polynomial || !polynomial->poly_order_minus1.data ||
                !polynomial->linear_interp_flag.data || !polynomial->poly_coef.list ||
                polynomial->poly_order_minus1.len < pieces ||
                polynomial->linear_interp_flag.len < pieces ||
                polynomial->poly_coef.len < pieces)
            {
                return false;
            }

            for (uint32_t piece = 0; piece < pieces; ++piece)
            {
                if (polynomial->linear_interp_flag.data[piece])
                {
                    // libdovi exposes this syntax, but does not provide the
                    // undocumented interpolation endpoint values.
                    return false;
                }
                const DoviU64Data *coefficients = LibdoviData2DAt(polynomial->poly_coef, piece);
                if (!coefficients || !coefficients->data || coefficients->len < 1)
                {
                    return false;
                }

                target.method[piece] = 0;
                if (polynomial->poly_order_minus1.data[piece] > 1)
                {
                    return false;
                }
                target.polyOrder[piece] = static_cast<uint8_t>(
                    polynomial->poly_order_minus1.data[piece] + 1);
                const size_t coefficientCount = static_cast<size_t>(target.polyOrder[piece]) + 1;
                if (coefficients->len < coefficientCount)
                {
                    return false;
                }
                const DoviI64Data *integer = LibdoviData2DAt(polynomial->poly_coef_int, piece);
                if (header.coefficient_data_type == 0 &&
                    (!integer || !integer->data || integer->len < coefficientCount))
                {
                    return false;
                }
                for (uint32_t coefficient = 0; coefficient <= target.polyOrder[piece]; ++coefficient)
                {
                    target.polyCoeffs[piece][coefficient] = LibdoviSignedCoefficient(
                        integer, coefficients, coefficient, header.coefficient_data_type,
                        denominator);
                }
            }
        }
        else if (source.mapping_idc == 1)
        {
            const DoviMMRCurve *mmr = source.mmr;
            if (!mmr || !mmr->mmr_order_minus1.data ||
                !mmr->mmr_constant.data || !mmr->mmr_coef.list ||
                mmr->mmr_order_minus1.len < pieces || mmr->mmr_constant.len < pieces ||
                mmr->mmr_coef.len < pieces)
            {
                return false;
            }

            for (uint32_t piece = 0; piece < pieces; ++piece)
            {
                target.method[piece] = 1;
                if (mmr->mmr_order_minus1.data[piece] > 2)
                {
                    return false;
                }
                target.mmrOrder[piece] = static_cast<uint8_t>(
                    mmr->mmr_order_minus1.data[piece] + 1);
                const DoviU64Data2D *orders = LibdoviData3DAt(mmr->mmr_coef, piece);
                if (!orders || !orders->list || orders->len < target.mmrOrder[piece])
                {
                    return false;
                }
                const DoviI64Data *constantInteger =
                    mmr->mmr_constant_int.data && piece < mmr->mmr_constant_int.len
                        ? &mmr->mmr_constant_int
                        : nullptr;
                if (header.coefficient_data_type == 0 &&
                    (!constantInteger || !constantInteger->data || piece >= constantInteger->len))
                {
                    return false;
                }
                target.mmrConstant[piece] = LibdoviSignedCoefficient(
                    constantInteger, &mmr->mmr_constant, piece,
                    header.coefficient_data_type, denominator);
                for (uint32_t order = 0; order < target.mmrOrder[piece]; ++order)
                {
                    const DoviU64Data *coefficients = orders->list[order];
                    if (!coefficients || !coefficients->data || coefficients->len < 7)
                    {
                        return false;
                    }
                    const DoviI64Data2D *integerOrders =
                        LibdoviData3DAt(mmr->mmr_coef_int, piece);
                    const DoviI64Data *integer = integerOrders
                        ? LibdoviData2DAt(*integerOrders, order)
                        : nullptr;
                    if (header.coefficient_data_type == 0 &&
                        (!integer || !integer->data || integer->len < 7))
                    {
                        return false;
                    }
                    for (uint32_t coefficient = 0; coefficient < 7; ++coefficient)
                    {
                        target.mmrCoeffs[piece][order][coefficient] = LibdoviSignedCoefficient(
                            integer, coefficients, coefficient, header.coefficient_data_type,
                            denominator);
                    }
                }
            }
        }
        else
        {
            return false;
        }
    }

    if (mapping->nlq && mapping->nlq_method_idc == 0 &&
        !header.disable_residual_flag && destination.elBitDepth > 0 &&
        destination.elBitDepth <= 30)
    {
        const DoviRpuDataNlq &nlq = *mapping->nlq;
        const float elScale = CodeValueScale(destination.elBitDepth);
        const float elMax = static_cast<float>((uint64_t{ 1 } << destination.elBitDepth) - 1u);
        bool nonTrivial = false;
        for (uint32_t component = 0; component < 3; ++component)
        {
            const float vdrInMax = LibdoviUnsignedCoefficient(
                nlq.vdr_in_max_int[component], nlq.vdr_in_max[component],
                header.coefficient_data_type, denominator);
            const float slope = LibdoviUnsignedCoefficient(
                nlq.linear_deadzone_slope_int[component], nlq.linear_deadzone_slope[component],
                header.coefficient_data_type, denominator);
            const float threshold = LibdoviUnsignedCoefficient(
                nlq.linear_deadzone_threshold_int[component],
                nlq.linear_deadzone_threshold[component],
                header.coefficient_data_type, denominator);
            nonTrivial = nonTrivial || nlq.nlq_offset[component] != 0 ||
                std::fabs(vdrInMax - 1.0f) > 1e-6f || slope != 0.0f || threshold != 0.0f;
            destination.nlqOffset[component] = nlq.nlq_offset[component] * elScale;
            destination.nlqSlope[component] = slope * elMax;
            destination.nlqThreshold[component] = threshold - 0.5f * slope;
        }
        destination.nlqActive = destination.elPresent && nonTrivial;
    }

    return true;
}

static void CopyRawRpuMetadata(
    DolbyVisionMetadataProperty &destination,
    DoviRpuOpaque *rpu)
{
    const DoviRpuDataHeader *header = dovi_rpu_get_header(rpu);
    bool hasVdrDmMetadata = false;
    bool mappingComplete = false;
    if (header)
    {
        if (destination.profile == 0)
        {
            destination.profile = header->guessed_profile;
        }
        destination.blBitDepth = static_cast<uint8_t>(std::clamp<uint64_t>(
            header->bl_bit_depth_minus8 + 8, 0, 255));
        destination.elBitDepth = static_cast<uint8_t>(std::clamp<uint64_t>(
            header->el_bit_depth_minus8 + 8, 0, 255));
        destination.vdrBitDepth = static_cast<uint8_t>(std::clamp<uint64_t>(
            header->vdr_bit_depth_minus8 + 8, 0, 255));
        destination.blPresent = true;
        // `el_type` describes the RPU syntax.  It is not the stream's
        // enhancement-layer presence flag; profile 8 commonly carries an EL
        // bit depth in the RPU while the actual bitstream has no EL plane.
        // Keep `elPresent` from dvcC/configuration only.
        hasVdrDmMetadata = header->vdr_dm_metadata_present_flag;
        if (!header->use_prev_vdr_rpu_flag)
        {
            const DoviRpuDataMapping *mapping = dovi_rpu_get_data_mapping(rpu);
            mappingComplete = CopyRawRpuMapping(destination, *header, mapping);
            dovi_rpu_free_data_mapping(mapping);
        }
        dovi_rpu_free_header(header);
    }

    if (!hasVdrDmMetadata)
    {
        return;
    }

    const DoviVdrDmData *dm = dovi_rpu_get_vdr_dm_data(rpu);
    if (!dm)
    {
        return;
    }

    // A compressed DM RPU carries only IDs and this frame's scene marker.
    // Its matrix and display fields are defaults until a decoder restores the
    // previous DM state, so never publish those zero values as real metadata.
    destination.sceneRefresh = dm->scene_refresh_flag != 0;
    if (!dm->compressed)
    {
        const int16_t yccToRgb[9] = {
            dm->ycc_to_rgb_coef0, dm->ycc_to_rgb_coef1, dm->ycc_to_rgb_coef2,
            dm->ycc_to_rgb_coef3, dm->ycc_to_rgb_coef4, dm->ycc_to_rgb_coef5,
            dm->ycc_to_rgb_coef6, dm->ycc_to_rgb_coef7, dm->ycc_to_rgb_coef8,
        };
        const int16_t rgbToLms[9] = {
            dm->rgb_to_lms_coef0, dm->rgb_to_lms_coef1, dm->rgb_to_lms_coef2,
            dm->rgb_to_lms_coef3, dm->rgb_to_lms_coef4, dm->rgb_to_lms_coef5,
            dm->rgb_to_lms_coef6, dm->rgb_to_lms_coef7, dm->rgb_to_lms_coef8,
        };
        const uint32_t yccOffset[3] = {
            dm->ycc_to_rgb_offset0,
            dm->ycc_to_rgb_offset1,
            dm->ycc_to_rgb_offset2,
        };
        for (int i = 0; i < 9; ++i)
        {
            destination.yccToRgb[i / 3][i % 3] = yccToRgb[i] / 8192.0f;
            destination.rgbToLms[i / 3][i % 3] = rgbToLms[i] / 16384.0f;
        }
        const float offsetScale = std::ldexp(1.0f, destination.profile == 4 ? -30 : -28);
        for (int i = 0; i < 3; ++i)
        {
            destination.yccToRgbOffset[i] = yccOffset[i] * offsetScale;
        }

        destination.hasSourceLuminance = true;
        destination.sourceMinPq = dm->source_min_pq / 4095.0f;
        destination.sourceMaxPq = dm->source_max_pq / 4095.0f;
        if (const DoviExtMetadataBlockLevel6 *level6 = dm->dm_data.level6)
        {
            destination.hasStaticHdr = true;
            destination.masteringMaxLuminance = level6->max_display_mastering_luminance;
            destination.masteringMinLuminance =
                level6->min_display_mastering_luminance / 10000.0f;
            destination.maxCLL = level6->max_content_light_level;
            destination.maxFALL = level6->max_frame_average_light_level;
        }
        destination.valid = mappingComplete && destination.profile != 0 && destination.profile != 4;
    }
    dovi_rpu_free_vdr_dm_data(dm);
}
#endif

} // namespace
#endif

bool DolbyVisionPipeline::Populate(
    const AVFrame *frame,
    const AVDOVIDecoderConfigurationRecord *configuration,
    DolbyVisionMetadataProperty &metadata)
{
#if !HAVE_FFMPEG
    (void)frame;
    (void)configuration;
    (void)metadata;
    return false;
#else
    metadata = {};
    metadata.type = PropertyType::DolbyVisionMetadata;
    CopyOptionalConfiguration(metadata, configuration);
    if (!frame)
    {
        return false;
    }

    const AVFrameSideData *rawRpu = av_frame_get_side_data(frame, AV_FRAME_DATA_DOVI_RPU_BUFFER);
    if (rawRpu && rawRpu->data && rawRpu->size)
    {
        metadata.rpuPresent = true;
#if defined(MONTAGE_DOVI_PARSER)
        // libdovi accepts the HEVC UNSPEC-62 form carried by FFmpeg. The
        // parsed FFmpeg metadata below remains the ABI-stable fallback for
        // builds where libdovi is not exposed separately by the FFmpeg target.
        DoviRpuOpaque *rpu = dovi_parse_unspec62_nalu(rawRpu->data, rawRpu->size);
        // libdovi keeps parse errors in the opaque result and can return a
        // non-null object on failure. Do not read header fields until that
        // state has been checked.
        if (rpu && !dovi_rpu_get_error(rpu))
        {
            // FFmpeg remains the source for a complete stateful curve/matrix
            // representation. libdovi supplements raw-only frames with the
            // header and non-compressed static DM information.
            CopyRawRpuMetadata(metadata, rpu);
        }
        if (rpu)
        {
            dovi_rpu_free(rpu);
        }
#endif
    }

    const AVFrameSideData *parsed = av_frame_get_side_data(frame, AV_FRAME_DATA_DOVI_METADATA);
    const AVDOVIMetadata *parsedMetadata = nullptr;
    if (ValidateMetadataSideData(parsed, &parsedMetadata))
    {
        CopyMetadata(metadata, *parsedMetadata);
		// The decoder configuration carries authoritative BL/EL presence bits.
		CopyOptionalConfiguration(metadata, configuration);
    }

    // A raw RPU with a new mapping and an uncompressed DM payload can be
    // processed directly. RPUs that reference a previous mapping/DM still
    // require FFmpeg's stateful parsed side-data path.

    const AVFrameSideData *contentLight = av_frame_get_side_data(frame, AV_FRAME_DATA_CONTENT_LIGHT_LEVEL);
    if (contentLight && contentLight->data && contentLight->size >= sizeof(AVContentLightMetadata))
    {
        const auto *light = reinterpret_cast<const AVContentLightMetadata *>(contentLight->data);
        metadata.maxCLL = light->MaxCLL;
        metadata.maxFALL = light->MaxFALL;
    }

    return metadata.valid;
#endif
}

}
