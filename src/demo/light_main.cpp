#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "light_demo.hpp"

#include <memory>
#include <optional>

namespace {
struct AppState {
  dusk::GraphicsContext graphics;
  dusk::demo::LightDemo demo;
};
} // namespace

SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  *appstate = nullptr;

  auto state = std::make_unique<AppState>();
  if (!state->graphics.init(1280, 720) || !state->demo.init(state->graphics)) {
    return SDL_APP_FAILURE;
  }
  *appstate = state.release();
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
  if (event->type == SDL_EVENT_QUIT ||
      (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_ESCAPE)) {
    return SDL_APP_SUCCESS;
  }
  if (appstate) {
    static_cast<AppState *>(appstate)->demo.handleEvent(*event);
  }
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  auto &state = *static_cast<AppState *>(appstate);
  std::optional<dusk::Frame> frame = state.graphics.renderer().begin();
  if (!frame) {
    return SDL_APP_CONTINUE;
  }
  return state.demo.render(*frame) ? SDL_APP_CONTINUE : SDL_APP_FAILURE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
  (void)result;
  delete static_cast<AppState *>(appstate);
}
