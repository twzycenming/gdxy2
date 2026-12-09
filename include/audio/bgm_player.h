#pragma once

#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <SDL2/SDL_mixer.h>

namespace bgm {

bool start_loop_from_memory(const uint8_t* data, size_t size);
bool play_mp3_from_memory(const uint8_t* data,size_t size);
bool is_playing();
void pause();
void resume();
bool is_paused();
void stop();
void set_volume(int volume);
int  get_volume();
void adjust_volume(int delta);

} // namespace bgm