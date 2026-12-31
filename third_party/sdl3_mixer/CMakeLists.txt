include(FetchContent)

set(BUILD_SHARED_LIBS OFF)

set(SDLMIXER_AIFF OFF)
set(SDLMIXER_VOC OFF)
set(SDLMIXER_AU OFF)
set(SDLMIXER_FLAC_LIBFLAC OFF)
set(SDLMIXER_FLAC_DRFLAC OFF)
set(SDLMIXER_GME OFF)
set(SDLMIXER_MOD_XMP OFF)
set(SDLMIXER_MP3_MPG123 OFF)
set(SDLMIXER_MIDI OFF)
set(SDLMIXER_OPUS OFF)
set(SDLMIXER_VORBIS_STB OFF)
set(SDLMIXER_VORBIS_VORBISFILE OFF)
set(SDLMIXER_WAVPACK OFF)

FetchContent_Declare(SDL3_mixer
    GIT_REPOSITORY "https://github.com/libsdl-org/SDL_mixer"
    GIT_TAG "release-3.2.2"
    # The WAV and dr_mp3 decoders are in-tree. Skip unused codec submodules.
    GIT_SUBMODULES ""
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE
)

FetchContent_MakeAvailable(SDL3_mixer)
