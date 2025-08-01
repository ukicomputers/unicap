// unicap v1 (https://github.com/ukicomputers/unicap)
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <sys/ipc.h>
#include <sys/shm.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/pixfmt.h>
#include <libavutil/hwcontext.h>
#include <libswscale/swscale.h>
#include <libavformat/avformat.h>
}

#include <ctime>
#include <iostream>
#include <vector>
#include <functional>
#include <chrono>
#include <thread>

#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <errno.h>

#include <signal.h>
using namespace std;

void log(const string log, const int level = 0) {
    cout << "[" << time(nullptr) << "] ";

    if (level == 1) {
        cout << "\033[33m";
    } else if (level == 2) {
        cout << "\033[31m";
    }

    cout << log;

    if (level > 0) {
        cout << "\033[0m";
    }

    cout << "\n";
}

volatile sig_atomic_t stop = 0;
void stopHandler(int) {
    stop = 1;
}

// socket things
int networkSocket;
struct sockaddr_in socketDestination{};

int avioWritePacket(void *opaque, uint8_t *buffer, int bufferSize) {
    int sent = send(networkSocket, buffer, bufferSize, 0);
    if(sent < 0) {
        return AVERROR(errno);
    }

    return bufferSize;
}

// returns
// 1 - display initialization error
// 2 - hardware device opening failed
// 3 - ffmpeg/encoder error
// 4 - unsupported argument passed
// 5 - error opening stream

int main(int argc, char *argv[]) {
    cout << "starting unicap v" << VERSION << "\n";

    // variables
    int framerate = 60;
    int quality = 26; // 0 - best, 51 - worst
    string encoder = "h264_vaapi";
    string renderer = "/dev/dri/renderD128";
    int streamPort = 5000;

    // help
    {
        const string helpString =
            "usage:\n"
            "  --help        displays this help and exit\n"
            "  --framerate   sets how many frames per second (FPS) is captured. default value is " + to_string(framerate) + ".\n"
            "  --encoder     specifies what video encoder to use. you may view the list of available encoders with \"ffmpeg -encoders | grep vaapi\". default encoder is " + encoder + ".\n"
            "  --renderer    specifies path to the hardware DRI device for accelerated video encoding. by default, it uses generic " + renderer + ".\n"
            "  --quality     sets quality of the picture using CQP standard. 0 is the best quality, while 51 is the worst. default value is " + to_string(quality) + ".\n"
            "  --port        specifies which local port to use for streaming. default port is " + to_string(streamPort) + ".\n"
            "\n"
            "environment variables:\n"
            "  DISPLAY       sets what X display to use for capture\n"
            "  XAUTHORITY    specifies cookie path for display authorization. if the display doesn't use auth, or if the cookie is located at default path, you don't need to provide it.";
        
        const string warn = "argument isn't used since it's improperly passed";

        for(int i = 1; i < argc; i++) {
            const string arg = argv[i];

            if(arg == "--help") {
                cout << helpString << "\n";
                return 0;
            } else if(arg == "--framerate") {
                if(i + 1 < argc) {
                    try {
                        framerate = stoi(argv[++i]);
                    } catch (const exception) {
                        log("framerate " + warn, 1);
                    }
                } else {
                    log("framerate " + warn, 1);
                }
            } else if(arg == "--encoder") {
                if(i + 1 < argc) {
                    encoder = string(argv[++i]);
                } else {
                    log("encoder " + warn, 1);
                }
            } else if(arg == "--renderer") {
                if(i + 1 < argc) {
                    renderer = string(argv[++i]);
                } else {
                    log("renderer " + warn, 1);
                }
            } else if(arg == "--quality") {
                if(i + 1 < argc) {
                    try {
                        quality = stoi(argv[++i]);
                        if(quality < 1) {
                            quality = 1;
                            log("setting quality level to best (provided level is out of bounds)", 1);
                        } else if(quality > 51) {
                            quality = 51;
                            log("setting quality level to worst (provided level is out of bounds)", 1);
                        }
                    } catch (const exception) {
                        log("quality " + warn, 1);
                    }
                } else {
                    log("quality " + warn, 1);
                }
            } else if(arg == "--port") {
                if(i + 1 < argc) {
                    try {
                        streamPort = stoi(argv[++i]);
                    } catch (const exception) {
                        log("port " + warn, 1);
                    }
                } else {
                    log("port " + warn, 1);
                }
            } else {
                cout << "unknown/unsupported argument " << arg << "\n\n";
                cout << helpString << "\n";
                return 4;
            }
        }
    }

    // DISPLAY variable
    const char *displayEnv = getenv("DISPLAY");
    if (!displayEnv) {
        log("Failed to start since X display variable isn't set", 2);
        return 1;
    }

    // display initialization
    // TODO: remote control with XTest or faked /dev/uinput via kernel
    Display *display = XOpenDisplay(nullptr);
    if (!display) {
        log("Failed to open display. Maybe specify XAUTHORITY if your display requires authentication?", 2);
        return 1;
    }

    int screen = DefaultScreen(display);

    Window root = RootWindow(display, screen);
    int width = DisplayWidth(display, screen);
    int height = DisplayHeight(display, screen);

    // initialization code
    XImage *image;
    function<void()> fetchImage = [&]() {
        // default image get function - get image via IPC (XGetImage)
        image = XGetImage(display, root, 0, 0, width, height, AllPlanes, ZPixmap);
    };

    XShmSegmentInfo shminfo;
    bool usingShm = false;

    // check if XShm is even available
    if(XShmQueryExtension(display)) {
        XImage *tempImage = XShmCreateImage(display, DefaultVisual(display, screen), DefaultDepth(display, screen), ZPixmap, nullptr, &shminfo, width, height);
        
        // get shared memory
        shminfo.shmid = shmget(IPC_PRIVATE, tempImage->bytes_per_line * tempImage->height, IPC_CREAT | 0777);

        if(shminfo.shmid < 0) {
            log("Failing back to XGetImage because getting shared memory segment failed", 2);
            XDestroyImage(tempImage);
        } else {
            shminfo.shmaddr = tempImage->data = static_cast<char *>(shmat(shminfo.shmid, 0, 0)); // attach to defined segment
            shminfo.readOnly = false;
            XShmAttach(display, &shminfo);
            
            image = tempImage;
            usingShm = true;
            fetchImage = [&]() {
                XShmGetImage(display, root, image, 0, 0, AllPlanes);    
            };
        }
    } else {
        log("Failing back to XGetImage since XShm extension isn't available on specified display", 1);
    }

    // FFmpeg part
    AVBufferRef *hwDeviceCtx = nullptr; // direct hardware renderer
    
    {
        // initialize hardware
        const int err = av_hwdevice_ctx_create(&hwDeviceCtx, AV_HWDEVICE_TYPE_VAAPI, renderer.c_str(), nullptr, 0);
        if(err < 0) {
            log("Failed to create hardware (VAAPI) device " + renderer, 2);
            return 2;
        }
    }

    // initialize h264_vaapi encoder
    const AVCodec *codec = avcodec_find_encoder_by_name(encoder.c_str());
    
    // codec settings
    AVCodecContext *encoderCtx = avcodec_alloc_context3(codec);

    {
        encoderCtx->hw_device_ctx = av_buffer_ref(hwDeviceCtx);
        encoderCtx->width = width;
        encoderCtx->height = height;
        encoderCtx->time_base = {1, framerate};
        encoderCtx->framerate = {framerate, 1}; // framerate per 1 second
        encoderCtx->pix_fmt = AV_PIX_FMT_VAAPI;
        encoderCtx->max_b_frames = 0;
        encoderCtx->flags |= AV_CODEC_FLAG_LOW_DELAY;

        // use custom quality settings
        av_opt_set(encoderCtx->priv_data, "rc_mode", "CQP", 0);
        av_opt_set_int(encoderCtx->priv_data, "qp", quality, 0);

        av_opt_set(encoderCtx->priv_data, "tune", "zerolatency", 0);
    }

    // use NV12 buffers (required by VAAPI/GPU/QSV)
    {
        AVBufferRef *hwFrames = av_hwframe_ctx_alloc(hwDeviceCtx);
        auto *frames = (AVHWFramesContext *)(hwFrames->data);
        frames->format = AV_PIX_FMT_VAAPI;
        frames->sw_format = AV_PIX_FMT_NV12;
        frames->width = width;
        frames->height = height;
        frames->initial_pool_size = 20; // fixed
        av_hwframe_ctx_init(hwFrames);
        encoderCtx->hw_frames_ctx = av_buffer_ref(hwFrames);
        av_buffer_unref(&hwFrames); // cleanup
    }

    // finally, initialize the codec/encoder
    {
        const int err = avcodec_open2(encoderCtx, codec, nullptr);;
        if(err < 0) {
            log("Codec initialization failed", 2);
            return 3;
        }
    }

    // initialize software converter - BGRA to NV12 (normal picture to video)
    // TODO: do this on the GPU in the future maybe (for Intel there is direct approach, superuser #1777960)
    SwsContext *ccCtx = sws_getContext(
        width, height, AV_PIX_FMT_BGRA, // input
        width, height, AV_PIX_FMT_NV12, // output
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr // flags
    );

    // frame/image in NV12 (converted) format
    AVFrame *ccFrame = av_frame_alloc();

    {
        ccFrame->format = AV_PIX_FMT_NV12;
        ccFrame->width = width;
        ccFrame->height = height;
        av_frame_get_buffer(ccFrame, 0);
    }
    
    // convenience (BGRA lives in one block)
    const uint8_t *imageData[4] = { (uint8_t *)image->data, nullptr, nullptr, nullptr };
    const int imageLinesize[4] = { image->bytes_per_line, 0, 0, 0 };
    
    const auto frametime = chrono::duration<double>(1.0 / framerate);

    // initialize socket
    // TODO: use SSL and auth
    networkSocket = socket(AF_INET, SOCK_STREAM, 0); // IPv4 only, use TCP
    if(networkSocket < 0) {
        log("Failed initializing socket", 2);
        return 5;
    }

    {
        // socket options
        const int on = 1;
        setsockopt(networkSocket, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
        setsockopt(networkSocket, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
        socketDestination.sin_family = AF_INET;
        socketDestination.sin_port = htons(streamPort);
        socketDestination.sin_addr.s_addr = htonl(INADDR_ANY);
    }

    {
        const int err = bind(networkSocket, (struct sockaddr *)&socketDestination, sizeof(socketDestination));
        if(err < 0) {
            log("Failed opening (binding) stream port", 2);
            return 5;
        }
    }

    {
        const int err = listen(networkSocket, 1); // TODO: support multiple clients maybe
        if(err < 0) {
            log("Failed to start listening on stream port", 2);
            return 5;
        }

        log("Started listening for incoming connection on port " + to_string(streamPort));
    }

    {
        // wait of incoming connection
        int clientSocket = accept(networkSocket, nullptr, nullptr);
        if(clientSocket < 0) {
            log("Failed to accept client connection", 2);
            return 5;
        }
        
        log("Client connected"); // TODO: maybe print out IP address
        close(networkSocket);
        networkSocket = clientSocket;
    }

    // initialize muxer
    AVFormatContext *outputFormatCtx = nullptr;
    avformat_alloc_output_context2(&outputFormatCtx, nullptr, "mpegts", nullptr);
    
    // prepare muxer output context
    {
        const int ioBufferSize = 32 * 1024; // smallest size required for ffmpeg
        uint8_t *ioBuffer = (uint8_t *)av_malloc(ioBufferSize);

        AVIOContext *avioCtx = avio_alloc_context(ioBuffer, ioBufferSize, 1, nullptr, nullptr, avioWritePacket, nullptr);
        outputFormatCtx->pb = avioCtx;
    }

    AVDictionary *muxerOptions = nullptr;
    
    {
        outputFormatCtx->max_delay = 0;
        outputFormatCtx->flags |= AVFMT_FLAG_NOBUFFER;
        av_dict_set(&muxerOptions, "omit_video_pes_length", "1", 0);
        av_dict_set(&muxerOptions, "muxdelay", "0", 0);
        av_dict_set(&muxerOptions, "muxpreload", "0", 0);
    }

    // stream part
    AVStream *stream = avformat_new_stream(outputFormatCtx, nullptr);
    avcodec_parameters_from_context(stream->codecpar, encoderCtx);

    {
        // initialize
        if(avformat_write_header(outputFormatCtx, &muxerOptions)) {
            log("Error initializing stream", 2);
            return 5;
        }
    }

    // initialize handlers
    signal(SIGINT, stopHandler);
    signal(SIGPIPE, stopHandler);

    unsigned long long frameCounter = 0;

    while(!stop) {
        const auto processingStart = chrono::steady_clock::now();

        // fetch X image
        fetchImage();
        if(!image) {
            log("Failed to capture frame from display", 1);
            continue;
        }

        // image format conversion
        sws_scale(ccCtx, imageData, imageLinesize, 0, height, ccFrame->data, ccFrame->linesize);

        ccFrame->pts = frameCounter++;

        // encode
        AVFrame *hwFrame = av_frame_alloc(); // hardware frame
        av_hwframe_get_buffer(encoderCtx->hw_frames_ctx, hwFrame, 0);
        av_hwframe_transfer_data(hwFrame, ccFrame, 0);
        hwFrame->pts = ccFrame->pts;
        avcodec_send_frame(encoderCtx, hwFrame);

        // recieve encoded frame
        AVPacket *pkt = av_packet_alloc();
        while(avcodec_receive_packet(encoderCtx, pkt) == 0) {
            pkt->stream_index = stream->index;
            av_packet_rescale_ts(pkt, encoderCtx->time_base, stream->time_base);

            {
                // send packet
                const int err = av_interleaved_write_frame(outputFormatCtx, pkt);
                if(err < 0) {
                    log("Failed sending frame #" + to_string(frameCounter) + " to the client", 1);
                }
            }

            av_packet_unref(pkt);
        }

        av_packet_free(&pkt);

        // cleanup
        av_frame_free(&hwFrame);

        // sleep overhead
        const auto processingEnd = chrono::steady_clock::now();
        const auto elapsed = processingEnd - processingStart;
        if(elapsed < frametime) {
            this_thread::sleep_for(frametime - elapsed);
        }
    }

    // finally, exit
    log("Exiting");
    
    if(usingShm) {
        XShmDetach(display, &shminfo);
        shmdt(shminfo.shmaddr);
        shmctl(shminfo.shmid, IPC_RMID, 0);
    }

    XDestroyImage(image);
    XCloseDisplay(display);
    
    av_write_trailer(outputFormatCtx);
    if(outputFormatCtx->pb) avio_close(outputFormatCtx->pb);
    avformat_free_context(outputFormatCtx);
    close(networkSocket);
    sws_freeContext(ccCtx);
    av_frame_free(&ccFrame);
    avcodec_free_context(&encoderCtx);
    av_buffer_unref(&hwDeviceCtx);

    return 0;
}