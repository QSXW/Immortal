#include "Raw.h"
#include "Vision/Processing/ScaleSimd.h"

#include <libraw/libraw.h>
#include <libraw/libraw_internal.h>
#include <concepts>

namespace Immortal
{
namespace Vision
{

template <class T>
concept SampleType = std::is_same_v<T, uint8_t> || std::is_same_v<T, uint16_t>;

unsigned short curve[0x10000];
template <SampleType T>
static bool ReadPixelsToPicture(Picture &dst, const libraw_processed_image_t &image)
{
    const size_t channels = image.colors;
    if (!dst.GetData() || image.bits != sizeof(T) * 8 ||
        (channels != 1 && channels != 3 && channels != 4) ||
        uint64_t(image.width) * image.height * channels * sizeof(T) > image.data_size)
    {
        return false;
    }
    if (channels == 3)
    {
        return ScaleSimd::ExpandRgb(dst.GetData(), dst.GetStride(), image.data,
                                    size_t(image.width) * 3 * sizeof(T), image.width, image.height, sizeof(T));
    }

    for (size_t y = 0; y < image.height; ++y)
    {
        const auto *input = reinterpret_cast<const T *>(image.data) + y * image.width * channels;
        auto *output = reinterpret_cast<T *>(dst.GetData() + y * dst.GetStride());
        for (size_t x = 0; x < image.width; ++x, input += channels, output += 4)
        {
            output[0] = input[0];
            output[1] = channels == 1 ? input[0] : input[1];
            output[2] = channels == 1 ? input[0] : input[2];
            output[3] = T(-1);
        }
    }
    return true;
}

RawCodec::RawCodec(Format outputFormat, int scale) :
    processor{},
    format{ outputFormat },
    scale{ scale }
{

}

RawCodec::~RawCodec()
{
	processor.reset();
}

CodecError RawCodec::Decode(const CodedFrame &codedFrame)
{
	auto data = codedFrame.GetData();
	auto size = codedFrame.GetSize();

    processor = std::make_shared<LibRaw>();
	if (processor->open_buffer(data, size) != LIBRAW_SUCCESS)
	{
		LOG::ERR("Failed to open buffer(0x{}) - size({})", (void *) data, size);
		return CodecError::ExternalFailed;
	}

	if (processor->unpack() != LIBRAW_SUCCESS)
	{
		LOG::ERR("Failed to unpack bayer layer");
		return CodecError::ExternalFailed;
	}

    if (format == Format::BayerLayerRGGB)
    {
		auto &rawdata = processor->imgdata.rawdata;
		auto &rawParams = rawdata.iparams;

		auto &sizes = rawdata.sizes;
		auto width  = rawdata.sizes.iwidth;
		auto height = rawdata.sizes.iheight;
		picture = Picture{ width, height, Format::BayerLayerRGGB };

		picture.SetData(((uint8_t *)(rawdata.raw_image + sizes.left_margin)) + sizes.raw_pitch * sizes.top_margin);
		picture.SetStride(0, sizes.raw_pitch);

        std::shared_ptr<LibRaw> ref = processor;
		picture.SetRelease([ref](void *) { ref->recycle(); });
    }
	else if (format == Format::RGBA16 || format == Format::RGBA8)
    {
		//processor->imgdata.params.user_qual     = 12;
		processor->imgdata.params.use_auto_wb   = 0;
		processor->imgdata.params.use_camera_wb = 1;
		processor->imgdata.params.no_auto_scale = false;
		processor->imgdata.params.output_bps = format == Format::RGBA16 ? 16 : 8;
		if (processor->dcraw_process() != LIBRAW_SUCCESS)
		{
			LOG::ERR("Failed to run dcraw_process");
			return CodecError::ExternalFailed;
		}

		int err = 0;
		libraw_processed_image_t *image = processor->dcraw_make_mem_image(&err);
		if (err != LIBRAW_SUCCESS || !image)
		{
			LibRaw::dcraw_clear_mem(image);
			LOG::ERR("Failed to make memory image");
			return CodecError::ExternalFailed;
		}

		picture = Picture{ image->width, image->height, format, true };
		const bool converted = format == Format::RGBA16
			? ReadPixelsToPicture<uint16_t>(picture, *image)
			: ReadPixelsToPicture<uint8_t>(picture, *image);
		LibRaw::dcraw_clear_mem(image);
		processor->recycle();
		if (!converted)
		{
			picture = {};
			return CodecError::CorruptStream;
		}
    }
	else
	{
		LOG::ERR("Raw Codec only support BayerLayerRGGB/RGBA16/RGB8 formats");
		return CodecError::UnsupportFormat;
	}

    return CodecError::Success;
}

CodecError RawCodec::DecodeHeader(CodedFrame &codedFrame, CodecInfo &Info)
{
	auto data = codedFrame.GetData();
	auto size = codedFrame.GetSize();

	LibRaw processor{};
	if (processor.open_buffer(data, size) != LIBRAW_SUCCESS)
	{
		LOG::ERR("Failed to open buffer(0x{}) - size({})", (void *) data, size);
		return CodecError::ExternalFailed;
	}

	auto &img = processor.imgdata;
	Info = CodecInfo{
		.mediaType = MediaType::Video,
		.codecId   = CodecId::RAW,
        .width     = uint32_t(img.sizes.width),
		.height    = uint32_t(img.sizes.height),
        .format    = Format::BayerLayerRGGB,
		.bitRate   = 0,
		.gopSize   = 0,
		.framerate = { 0, 1 },
		.timeBase  = { 0, 1},
		.displayOrientation = {}
	};

	return CodecError::Success;
}

void RawCodec::GetParams(RawParams *pParams)
{
	auto &color   = processor->imgdata.color;
	auto &colors  = processor->imgdata.idata.colors;
	auto &maximum = color.maximum;
	auto &black   = color.black;

	float dmin = DBL_MAX;
	float dmax = 0;

	auto &mul     = color.pre_mul;
	auto &pre_mul = color.pre_mul;
	auto &cam_mul = color.cam_mul;

	auto &cblack  = color.cblack;
	auto &white   = color.white;

	processor->subtract_black();
	for (int c = 0; c < SL_ARRAY_LENGTH(pParams->black); c++)
	{
		pParams->black[c] = cblack[c] / 65535.0;
	}

	bool use_camera_wb = true;
	if (use_camera_wb && cam_mul[0] > 0.00001f)
	{
		uint32_t sum[8];
		memset(sum, 0, sizeof sum);
		for (int row = 0; row < 8; row++)
		{
			for (int col = 0; col < 8; col++)
			{
				int c = processor->FC(row, col);
				int val = white[row][col] - cblack[c];
				if (val > 0)
				{
					sum[c] += val;
				}
				sum[c + 4]++;
			}
		}
		if (color.as_shot_wb_applied)
		{
			// Nikon sRAW: camera WB already applied:
			pre_mul[0] = pre_mul[1] = pre_mul[2] = pre_mul[3] = 1.0;
		}
		else if (sum[0] && sum[1] && sum[2] && sum[3])
		{
			for (int c = 0; c < 4; c++)
			{
				mul[c] = (float)sum[c + 4] / sum[c];
			}
		}
		else if (cam_mul[0] > 0.00001f && cam_mul[2] > 0.00001f)
		{
			memcpy(pre_mul, cam_mul, sizeof pre_mul);
		}
		else
		{
			processor->imgdata.process_warnings |= LIBRAW_WARN_BAD_CAMERA_WB;
		}
	}

	if (mul[1] == 0)
	{
		mul[1] = 1;
	}
	if (mul[3] == 0)
	{
		mul[3] = colors < 4 ? mul[1] : 1;
	}
	if (mul[1] == 0)
	{
		mul[1] = 1;
	}
	if (mul[3] == 0)
	{
		mul[3] = colors < 4 ? mul[1] : 1;
	}

	maximum -= black;
	for (int c = 0; c < SL_ARRAY_LENGTH(mul); c++)
	{
		dmin = std::min(dmin, mul[c]);
		dmax = std::max(dmax, mul[c]);
	}

	if (true /* !hightlight */)
	{
		dmax = dmin;
	}

	if (dmax > 0.00001 && maximum > 0)
	{
		for (int c = 0; c < SL_ARRAY_LENGTH(mul); c++)
		{
			pParams->scale[c] = (mul[c] /= dmax) * 65535.0 / maximum;
		}
	}
	else
	{
		pParams->scale[0] = 1.0f;
		pParams->scale[1] = 1.0f;
		pParams->scale[2] = 1.0f;
		pParams->scale[3] = 1.0f;
	}
}

void RawCodec::GetProjectionMatrix(float matrix[4][4])
{
	static const double(*out_rgb[])[3] = {
	    LibRaw_constants::rgb_rgb,
		LibRaw_constants::adobe_rgb,
	    LibRaw_constants::wide_rgb,
		LibRaw_constants::prophoto_rgb,
	    LibRaw_constants::xyz_rgb,
		LibRaw_constants::aces_rgb,
	    LibRaw_constants::dcip3d65_rgb,
		LibRaw_constants::rec2020_rgb
	};

	auto &color  = processor->imgdata.color;
	auto &colors = processor->imgdata.idata.colors;
	for (int i = 0; i < 3; i++)
	{
		for (int j = 0; j < colors; j++)
		{
			for (int k = matrix[i][j] = 0; k < 3; k++)
			{
				matrix[i][j] += out_rgb[0][i][k] * color.rgb_cam[k][j];
			}
		}
	}

	if (colors == 3)
	{
		matrix[3][3] = 1.0f;
	}
}

#define SQR(x) ((x) * (x))

void RawCodec::GetCurve(float *curve)
{
	auto &color = processor->imgdata.color;
	auto &gamm = processor->imgdata.params.gamm;

	int i;
	double g[6], bnd[2] = {0, 0}, r;
	int imax = (8192 << 3) / processor->imgdata.params.bright;
	float pwr = 0.45 * 0.5;
	float ts  = 4.5;
	int mode = 2;

	g[0] = pwr;
	g[1] = ts;
	g[2] = g[3] = g[4] = 0;
	bnd[g[1] >= 1] = 1;
	if (g[1] && (g[1] - 1) * (g[0] - 1) <= 0)
	{
		for (i = 0; i < 48; i++)
		{
			g[2] = (bnd[0] + bnd[1]) / 2;
			if (g[0])
			bnd[(pow(g[2] / g[1], -g[0]) - 1) / g[0] - 1 / g[2] > -1] = g[2];
			else
			bnd[g[2] / exp(1 - 1 / g[2]) < g[1]] = g[2];
		}
		g[3] = g[2] / g[1];
		if (g[0])
			g[4] = g[2] * (1 / g[0] - 1);
	}
	if (g[0])
		g[5] = 1 / (g[1] * SQR(g[3]) / 2 - g[4] * (1 - g[3]) +
					(1 - pow(g[3], 1 + g[0])) * (1 + g[4]) / (1 + g[0])) -
				1;
	else
		g[5] = 1 / (g[1] * SQR(g[3]) / 2 + 1 - g[2] - g[3] -
					g[2] * g[3] * (log(g[3]) - 1)) -
				1;
	if (!mode--)
	{
		memcpy(gamm, g, sizeof gamm);
		return;
	}
	for (i = 0; i < 0x10000; i++)
	{
		color.curve[i] = 0xffff;
		if ((r = (double)i / imax) < 1)
			color.curve[i] =
				0x10000 *
				(mode ? (r < g[3] ? r * g[1]
								: (g[0] ? pow(r, g[0]) * (1 + g[4]) - g[4]
										: log(r) * g[2] + 1))
					: (r < g[2] ? r / g[1]
								: (g[0] ? pow((r + g[4]) / (1 + g[4]), 1 / g[0])
										: exp((r - 1) / g[2]))));
	}

	for (int i = 0; i < SL_ARRAY_LENGTH(color.curve); i++)
	{
		curve[i] = (float)color.curve[i] / 65535.0;
	}
}

DisplayOrientation RawCodec::GetDisplayOrientation()
{
	DisplayOrientation displayOrientation = {
		.hflip                 = 0,
		.anticlockwiseRotation = 0
	};

	if (processor->imgdata.sizes.flip > 0 && processor->imgdata.sizes.flip < 8)
	{
		int rotations[9] = {0, 0, 0, 0, 0, -90, -180, 0, 0};
		displayOrientation.anticlockwiseRotation = rotations[processor->imgdata.sizes.flip];
	}

	return displayOrientation;
}

Picture RawCodec::DecodeThumbnail(const CodedFrame &codedFrame)
{
	auto data = codedFrame.GetData();
	auto size = codedFrame.GetSize();
	processor = std::make_shared<LibRaw>();

	if (processor->open_buffer(data, size) != LIBRAW_SUCCESS)
	{
		LOG_ERROR("[LibRaw] Error when open buffer!");
		return {};
	}

	if (processor->unpack_thumb() != LIBRAW_SUCCESS)
	{
		return {};
	}

	auto &thumbnail = processor->imgdata.thumbnail;
	if (thumbnail.tformat == LIBRAW_THUMBNAIL_JPEG)
	{
		Picture picture{ thumbnail.tlength, 1, Format::R8 };
		picture.SetData(thumbnail.thumb);

		std::shared_ptr<LibRaw> ref = processor;
		picture.SetRelease([ref](void *) { ref->recycle(); });

		return picture;
	}
	else if (thumbnail.tformat == LIBRAW_THUMBNAIL_BITMAP)
	{
		if (!thumbnail.thumb || (thumbnail.tcolors && thumbnail.tcolors != 3) ||
			uint64_t(thumbnail.twidth) * thumbnail.theight * 3 > thumbnail.tlength)
		{
			return {};
		}
		Picture picture{ thumbnail.twidth, thumbnail.theight, Format::RGBA8, true };
		if (!ScaleSimd::ExpandRgb(picture.GetData(), picture.GetStride(),
			reinterpret_cast<const uint8_t *>(thumbnail.thumb), size_t(thumbnail.twidth) * 3,
			thumbnail.twidth, thumbnail.theight, 1))
		{
			return {};
		}
		return picture;
	}

	return {};
}

}
}
