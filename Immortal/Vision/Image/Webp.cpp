#include "Webp.h"

#if HAVE_WEBP
#include <webp/decode.h>
#include <webp/encode.h>
#endif

namespace Immortal
{
namespace Vision
{

#if HAVE_WEBP
WebpCodec::WebpCodec() :
    Super{}
{

}

WebpCodec::~WebpCodec()
{

}

CodecError WebpCodec::Decode(const CodedFrame &codedFrame)
{
    int width, height, depth;

    Format format = Format::RGBA8;
	uint8_t *data = WebPDecodeRGBA(codedFrame.GetData(), codedFrame.GetSize(), &width, &height);
    if (!data)
    {
        return CodecError::CorruptedBitstream;
    }

	picture = Picture{uint32_t(width), uint32_t(height), format};
	picture.SetData(data);
	picture.SetStride(0, width * format.GetTexelSize());
	picture.SetRelease([](void *data) {
		WebPFree(data);
	});

    return CodecError::Success;
}

CodecError WebpCodec::Encode(const Picture &picture, CodedFrame &codedFrame)
{
    return CodecError::NotImplement;
}

#endif

}
}
