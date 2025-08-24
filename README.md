# unicap
Tired of using complex software like Sunshine/Moonlight or Steam Link that can't work in Docker containers, or in headless X servers? You can use *unicap*! It's easy to start; it connects to **specified X server** without any constrains, and shares your screen over the local network using TCP and **mpegts**, with very small delay (thanks to it's simplicity) using **VAAPI** to encode video, and you can connect to it by any means (in web browser, using VLC media player, or any other "network video reader").

*\* if attaching to video stream via webpage JavaScript, you may need to use WebSockets, and you can use solution like [websockify](https://github.com/novnc/websockify)*

You can also view video demo [here](https://youtu.be/I8Uv1BbS0d0) (YouTube).

## Running
You can build unicap yourself (check *Build* section below) or download already built executable from the *Release* page. If downloaded, in some cases you may need to set app as executable:
```bash
chmod +x ./unicap-v1.0-x86_64
```
After that, you can run unicap from the terminal with just:
```bash
./unicap-v1.0-x86_64
```
Note if you don't have FFmpeg installed on your system during runtime, you can do so by installing just the `ffmpeg` package (it's all that's required):
```bash
apt install ffmpeg
```
To view the stream now, you can connect to it via `tcp://<server IP>:<port of the stream>`. In example below, we will use `localhost` as example, playing back in using `ffplay` (FFmpeg player) as fast as possible:
```bash
ffplay -fflags nobuffer -flags low_delay -framedrop tcp://localhost:5000
```
If you use VLC media player, you will experience a big delays (video will not be transported in real time), since it uses options like `network caching`. Try to disable such options, to get real time experience. Using `ffplay` command from above, real time streaming is guaranteed (it varies from application to application, or your custom soluion).

## Building
Building *unicap* is easy. You need to have installed following build dependencies installed:
```bash
apt install pkg-config \
            libx11-dev libxext-dev \
            libavcodec-dev libavformat-dev libavutil-dev libswscale-dev
```
CMake and compiler of your choice is also required:
```bash
apt install build-essential \
            cmake
```
After that, just make the `build` directory, and *make* it:
```bash
mkdir build
cd build
cmake ..
make -j$(nproc)
```

## Executable options and usage
```
  --help        displays help and exits
  --framerate   sets how many frames per second (FPS) is captured. default value is 60.
  --encoder     specifies what video encoder to use. you may view the list of available encoders with "ffmpeg -encoders | grep vaapi". default encoder is h264_vaapi.
  --renderer    specifies path to the hardware DRI device for accelerated video encoding. by default, it uses generic /dev/dri/renderD128.
  --quality     sets quality of the picture using CQP standard. 0 is the best quality, while 51 is the worst. default value is 26.
  --port        specifies which local port to use for streaming. default port is 5000.

environment variables:
  DISPLAY       sets what X display to use for capture
  XAUTHORITY    specifies cookie path for display authorization. if the display doesn't use auth, or if the cookie is located at default path, you don't need to provide it.
```

## Note
unicap currently doesn't provide any authentication or security for sharing, so it is recommended to use it only on local, trusted network.

I know that the whole code is currently under just `main` function, but it's the best option currently, please don't judge.

unicap is part of the **ZeroGrid** project.
