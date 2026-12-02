#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "showcase.hpp"

#include <memory>

namespace {
struct AppState {
  dusk::GraphicsContext graphics;
  dusk::demo::Showcase showcase;
};
} // namespace

SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[]) {
  *appstate = nullptr;

  auto state = std::make_unique<AppState>();
  if (!state->graphics.init(dusk::demo::kShowcaseWidth,
                            dusk::demo::kShowcaseHeight)) {
    return SDL_APP_FAILURE;
  }
  if (!state->showcase.init(state->graphics, argc > 1 ? argv[1] : "assets/video.mp4")) {
    return SDL_APP_FAILURE;
  }

  *appstate = state.release();
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
  if (appstate) static_cast<AppState *>(appstate)->showcase.handleEvent(*event);
  if (event->type == SDL_EVENT_QUIT ||
      (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_ESCAPE)) {
    return SDL_APP_SUCCESS;
  }
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  auto &state = *static_cast<AppState *>(appstate);
  std::optional<dusk::Frame> frame = state.graphics.renderer().begin();
  if (!frame) {
    return SDL_APP_CONTINUE;
  }
  return state.showcase.render(*frame) ? SDL_APP_CONTINUE : SDL_APP_FAILURE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
  (void)result;
  delete static_cast<AppState *>(appstate);
}
