# Video playback

`VideoPlayer` decodes with FFmpeg on a worker thread and uploads RGBA frames through the current SDL_GPU command buffer. The decoded frame queue holds at most six frames. Video timestamps drive presentation, so rendering frequency does not set playback speed. Audio is sent to an SDL3 audio stream when the file has a supported audio track and an output device is available. The worker and queue belong to each player; multiple players can run independently.

## Build

Install SDL3, SDL3_image, SDL3_ttf, CMake, and the FFmpeg development packages for `libavformat`, `libavcodec`, `libavutil`, `libswscale`, and `libswresample`. On Debian or Ubuntu, the FFmpeg packages are `libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev`. CMake finds these through `pkg-config`; the matching shared FFmpeg libraries must be available at runtime.

```sh
cmake -S . -B build -G Ninja
cmake --build build
./build/duskgpu assets/video.mp4
```

The showcase takes an optional video path, defaulting to `assets/video.mp4`. Click **PLAY VIDEO** in the bottom bar. The overlay has pause/resume, restart, close, and a seek bar. Space toggles pause; Left and Right seek five seconds. The rest of the showcase continues rendering while the decoder works.

## Library use

```cpp
dusk::VideoPlayer player(context.getDevice());
if (player.open("assets/video.mp4")) player.play();

// Once per frame, before any render pass begins:
player.update(frame);

// Inside a render pass, in normal draw order:
player.draw(context.renderer(), target, dusk::Rect(100, 100, 640, 360),
            dusk::VideoScale::Contain);
```

`VideoScale::Stretch` fills the destination, `Contain` letterboxes, and `Cover` crops the source. Existing target scissor and blending rules apply because drawing uses `Renderer::drawTexture`. `pause`, `resume`, `stop`, `seek`, `setLooping`, `setVolume`, `getPosition`, and `getDuration` control each player independently. Keep the player alive only while its `Device` is alive, and destroy it before destroying the graphics context.

The current upload path converts every frame to RGBA on the CPU. The GPU texture and transfer buffer are reused until video resolution changes; SDL's resource cycling prevents writes from overwriting data in flight. Audio follows the monotonic playback clock with a bounded SDL stream queue; exact audio device clock synchronization and native YUV GPU sampling remain future optimizations.
