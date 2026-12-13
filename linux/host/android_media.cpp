// The NDK media API on the Linux host: formats work, decoding does not yet.
//
// runtime/frameworks/av_media.cpp plays a game's movies (AVPlayer) through AMediaExtractor / AMediaCodec / AImageReader.
// Here every source is refused (AMediaExtractor_setDataSource*), so a movie ends at once the way it does on a phone
// whose codecs cannot read it, and the game moves on. A libavcodec backend can take the place of these functions later.
#include <media/NdkImageReader.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaDataSource.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>

#include <map>
#include <string>

struct AMediaFormat {
    std::map<std::string, std::string> s;
    std::map<std::string, int64_t> i;
    std::map<std::string, float> f;
    std::string text;
};
struct AMediaExtractor {};
struct AMediaDataSource {};

extern "C" {

const char* AMEDIAFORMAT_KEY_BIT_RATE = "bitrate";
const char* AMEDIAFORMAT_KEY_CHANNEL_COUNT = "channel-count";
const char* AMEDIAFORMAT_KEY_COLOR_FORMAT = "color-format";
const char* AMEDIAFORMAT_KEY_COLOR_RANGE = "color-range";
const char* AMEDIAFORMAT_KEY_COLOR_STANDARD = "color-standard";
const char* AMEDIAFORMAT_KEY_DISPLAY_HEIGHT = "display-height";
const char* AMEDIAFORMAT_KEY_DISPLAY_WIDTH = "display-width";
const char* AMEDIAFORMAT_KEY_DURATION = "durationUs";
const char* AMEDIAFORMAT_KEY_FRAME_RATE = "frame-rate";
const char* AMEDIAFORMAT_KEY_HEIGHT = "height";
const char* AMEDIAFORMAT_KEY_LANGUAGE = "language";
const char* AMEDIAFORMAT_KEY_MIME = "mime";
const char* AMEDIAFORMAT_KEY_PCM_ENCODING = "pcm-encoding";
const char* AMEDIAFORMAT_KEY_SAMPLE_RATE = "sample-rate";
const char* AMEDIAFORMAT_KEY_SLICE_HEIGHT = "slice-height";
const char* AMEDIAFORMAT_KEY_STRIDE = "stride";
const char* AMEDIAFORMAT_KEY_WIDTH = "width";

AMediaFormat* AMediaFormat_new() { return new AMediaFormat(); }
media_status_t AMediaFormat_delete(AMediaFormat* f) {
    delete f;
    return AMEDIA_OK;
}
const char* AMediaFormat_toString(AMediaFormat* f) {
    f->text.clear();
    for (const auto& [k, v] : f->s) f->text += k + "=" + v + " ";
    for (const auto& [k, v] : f->i) f->text += k + "=" + std::to_string(v) + " ";
    return f->text.c_str();
}
bool AMediaFormat_getInt32(AMediaFormat* f, const char* name, int32_t* out) {
    auto it = f->i.find(name);
    if (it == f->i.end()) return false;
    *out = static_cast<int32_t>(it->second);
    return true;
}
bool AMediaFormat_getInt64(AMediaFormat* f, const char* name, int64_t* out) {
    auto it = f->i.find(name);
    if (it == f->i.end()) return false;
    *out = it->second;
    return true;
}
bool AMediaFormat_getFloat(AMediaFormat* f, const char* name, float* out) {
    auto it = f->f.find(name);
    if (it == f->f.end()) return false;
    *out = it->second;
    return true;
}
bool AMediaFormat_getString(AMediaFormat* f, const char* name, const char** out) {
    auto it = f->s.find(name);
    if (it == f->s.end()) return false;
    *out = it->second.c_str();
    return true;
}
void AMediaFormat_setInt32(AMediaFormat* f, const char* name, int32_t value) { f->i[name] = value; }

AMediaExtractor* AMediaExtractor_new() { return new AMediaExtractor(); }
media_status_t AMediaExtractor_delete(AMediaExtractor* e) {
    delete e;
    return AMEDIA_OK;
}
media_status_t AMediaExtractor_setDataSourceFd(AMediaExtractor*, int, off64_t, off64_t) {
    return AMEDIA_ERROR_UNSUPPORTED;
}
media_status_t AMediaExtractor_setDataSourceCustom(AMediaExtractor*, AMediaDataSource*) {
    return AMEDIA_ERROR_UNSUPPORTED;
}
size_t AMediaExtractor_getTrackCount(AMediaExtractor*) { return 0; }
AMediaFormat* AMediaExtractor_getTrackFormat(AMediaExtractor*, size_t) { return new AMediaFormat(); }
media_status_t AMediaExtractor_selectTrack(AMediaExtractor*, size_t) { return AMEDIA_ERROR_UNSUPPORTED; }
media_status_t AMediaExtractor_seekTo(AMediaExtractor*, int64_t, SeekMode) { return AMEDIA_ERROR_UNSUPPORTED; }
ssize_t AMediaExtractor_readSampleData(AMediaExtractor*, uint8_t*, size_t) { return -1; }
int64_t AMediaExtractor_getSampleTime(AMediaExtractor*) { return -1; }
bool AMediaExtractor_advance(AMediaExtractor*) { return false; }

AMediaDataSource* AMediaDataSource_new() { return new AMediaDataSource(); }
void AMediaDataSource_delete(AMediaDataSource* d) { delete d; }
void AMediaDataSource_setUserdata(AMediaDataSource*, void*) {}
void AMediaDataSource_setReadAt(AMediaDataSource*, AMediaDataSourceReadAt) {}
void AMediaDataSource_setGetSize(AMediaDataSource*, AMediaDataSourceGetSize) {}
void AMediaDataSource_setClose(AMediaDataSource*, AMediaDataSourceClose) {}

AMediaCodec* AMediaCodec_createDecoderByType(const char*) { return nullptr; }
media_status_t AMediaCodec_delete(AMediaCodec*) { return AMEDIA_OK; }
media_status_t AMediaCodec_configure(AMediaCodec*, const AMediaFormat*, ANativeWindow*, AMediaCrypto*, uint32_t) {
    return AMEDIA_ERROR_UNSUPPORTED;
}
media_status_t AMediaCodec_start(AMediaCodec*) { return AMEDIA_ERROR_UNSUPPORTED; }
media_status_t AMediaCodec_stop(AMediaCodec*) { return AMEDIA_OK; }
media_status_t AMediaCodec_flush(AMediaCodec*) { return AMEDIA_OK; }
ssize_t AMediaCodec_dequeueInputBuffer(AMediaCodec*, int64_t) { return -1; }
uint8_t* AMediaCodec_getInputBuffer(AMediaCodec*, size_t, size_t* out_size) {
    if (out_size) *out_size = 0;
    return nullptr;
}
media_status_t AMediaCodec_queueInputBuffer(AMediaCodec*, size_t, off_t, size_t, uint64_t, uint32_t) {
    return AMEDIA_ERROR_UNSUPPORTED;
}
ssize_t AMediaCodec_dequeueOutputBuffer(AMediaCodec*, AMediaCodecBufferInfo*, int64_t) { return -1; }
uint8_t* AMediaCodec_getOutputBuffer(AMediaCodec*, size_t, size_t* out_size) {
    if (out_size) *out_size = 0;
    return nullptr;
}
media_status_t AMediaCodec_releaseOutputBuffer(AMediaCodec*, size_t, bool) { return AMEDIA_OK; }
AMediaFormat* AMediaCodec_getOutputFormat(AMediaCodec*) { return new AMediaFormat(); }
media_status_t AMediaCodec_getName(AMediaCodec*, char** out_name) {
    if (out_name) *out_name = nullptr;
    return AMEDIA_ERROR_UNSUPPORTED;
}
void AMediaCodec_releaseName(AMediaCodec*, char*) {}

media_status_t AImageReader_new(int32_t, int32_t, int32_t, int32_t, AImageReader** reader) {
    if (reader) *reader = nullptr;
    return AMEDIA_ERROR_UNSUPPORTED;
}
void AImageReader_delete(AImageReader*) {}
media_status_t AImageReader_getWindow(AImageReader*, ANativeWindow** window) {
    if (window) *window = nullptr;
    return AMEDIA_ERROR_UNSUPPORTED;
}
media_status_t AImageReader_acquireNextImage(AImageReader*, AImage** image) {
    if (image) *image = nullptr;
    return AMEDIA_IMGREADER_NO_BUFFER_AVAILABLE;
}
media_status_t AImageReader_acquireLatestImage(AImageReader*, AImage** image) {
    if (image) *image = nullptr;
    return AMEDIA_IMGREADER_NO_BUFFER_AVAILABLE;
}
void AImage_delete(AImage*) {}
media_status_t AImage_getFormat(const AImage*, int32_t*) { return AMEDIA_ERROR_INVALID_OBJECT; }
media_status_t AImage_getWidth(const AImage*, int32_t*) { return AMEDIA_ERROR_INVALID_OBJECT; }
media_status_t AImage_getHeight(const AImage*, int32_t*) { return AMEDIA_ERROR_INVALID_OBJECT; }
media_status_t AImage_getNumberOfPlanes(const AImage*, int32_t*) { return AMEDIA_ERROR_INVALID_OBJECT; }
media_status_t AImage_getPlaneData(const AImage*, int, uint8_t**, int*) { return AMEDIA_ERROR_INVALID_OBJECT; }
media_status_t AImage_getPlanePixelStride(const AImage*, int, int32_t*) { return AMEDIA_ERROR_INVALID_OBJECT; }
media_status_t AImage_getPlaneRowStride(const AImage*, int, int32_t*) { return AMEDIA_ERROR_INVALID_OBJECT; }

}  // extern "C"
