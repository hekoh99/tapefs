cmake_minimum_required(VERSION 3.20)
project(TapeFS VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(CTest)

add_library(tapefs_protocol src/protocol/frame.cpp)
target_include_directories(tapefs_protocol PUBLIC src)

add_library(tapefs_codec
    src/codec/parameters.cpp
    src/codec/modulator.cpp
    src/codec/demodulator.cpp
    src/codec/synchronizer.cpp
)
target_include_directories(tapefs_codec PUBLIC src)

option(tapefsBuildAudio "Build PortAudio device integration" ON)
option(tapefsBuildDevTools "Build development executables" ${tapefsBuildAudio})
option(tapefsBuildWavTests "Build WAV and recording integration tests" ON)

if(tapefsBuildAudio)
    find_package(PkgConfig QUIET)

    if(PkgConfig_FOUND)
        pkg_check_modules(portAudio QUIET IMPORTED_TARGET portaudio-2.0)
    endif()

    if(TARGET PkgConfig::portAudio)
        set(portAudioTarget PkgConfig::portAudio)
    else()
        find_path(portAudioIncludeDir portaudio.h REQUIRED)
        find_library(portAudioLibrary NAMES portaudio portaudio_x64 portaudio_x86 REQUIRED)

        add_library(tapefsPortAudio UNKNOWN IMPORTED)
        set_target_properties(tapefsPortAudio PROPERTIES
            IMPORTED_LOCATION "${portAudioLibrary}"
            INTERFACE_INCLUDE_DIRECTORIES "${portAudioIncludeDir}"
        )

        set(portAudioTarget tapefsPortAudio)
    endif()

    add_library(tapefs_audio src/audio/input.cpp src/audio/output.cpp src/audio/stream.cpp)
    target_include_directories(tapefs_audio PUBLIC src)
    target_link_libraries(tapefs_audio PRIVATE ${portAudioTarget})
endif()

if(tapefsBuildDevTools OR (BUILD_TESTING AND tapefsBuildWavTests))
    find_package(SndFile CONFIG QUIET)

    if(NOT TARGET SndFile::sndfile)
        find_package(PkgConfig QUIET)

        if(PkgConfig_FOUND)
            pkg_check_modules(sndFile QUIET IMPORTED_TARGET sndfile)
        endif()

        if(TARGET PkgConfig::sndFile)
            add_library(SndFile::sndfile ALIAS PkgConfig::sndFile)
        else()
            find_path(sndFileIncludeDir sndfile.h REQUIRED)
            find_library(sndFileLibrary NAMES sndfile REQUIRED)

            add_library(SndFile::sndfile UNKNOWN IMPORTED)
            set_target_properties(SndFile::sndfile PROPERTIES
                IMPORTED_LOCATION "${sndFileLibrary}"
                INTERFACE_INCLUDE_DIRECTORIES "${sndFileIncludeDir}"
            )
        endif()
    endif()

    add_library(tapefs_dev_support tools/support/wav.cpp tools/support/pipeline.cpp)
    target_include_directories(tapefs_dev_support PUBLIC tools)
    target_link_libraries(tapefs_dev_support
        PUBLIC tapefs_protocol tapefs_codec
        PRIVATE SndFile::sndfile
    )
endif()

if(tapefsBuildDevTools)
    if(NOT tapefsBuildAudio)
        message(FATAL_ERROR "Development executables require tapefsBuildAudio=ON")
    endif()

    add_executable(encoder-test tools/encoderTest.cpp)
    add_executable(decoder-test tools/decoderTest.cpp)

    foreach(tool encoder-test decoder-test)
        target_link_libraries(${tool}
            PRIVATE tapefs_audio tapefs_dev_support
        )
    endforeach()
endif()

if(BUILD_TESTING)
    if(tapefsBuildAudio)
        add_executable(audio-test tests/audio/audioTest.cpp)
        target_link_libraries(audio-test PRIVATE tapefs_audio)
        add_test(NAME audio COMMAND audio-test)
    endif()

    add_executable(protocol-test tests/protocol/frameTest.cpp)
    target_link_libraries(protocol-test PRIVATE tapefs_protocol)
    add_test(NAME protocol COMMAND protocol-test)

    add_executable(codec-test tests/codec/signalTest.cpp)
    target_link_libraries(codec-test PRIVATE tapefs_codec)
    add_test(NAME codec COMMAND codec-test)

    add_executable(refactor-test tests/codec/refactorTest.cpp)
    target_link_libraries(refactor-test PRIVATE tapefs_codec)
    add_test(NAME refactor COMMAND refactor-test)

    add_executable(boundary-test tests/codec/boundaryTest.cpp)
    target_link_libraries(boundary-test PRIVATE tapefs_codec)
    add_test(NAME boundary COMMAND boundary-test)

    if(tapefsBuildWavTests)
        add_executable(pipeline-test tests/integration/pipelineTest.cpp)
        target_link_libraries(pipeline-test PRIVATE tapefs_dev_support)
        add_test(NAME integration COMMAND pipeline-test)

        add_executable(variable-frame-test tests/integration/variableFrameTest.cpp)
        target_link_libraries(variable-frame-test PRIVATE tapefs_dev_support)
        add_test(NAME variable-frame COMMAND variable-frame-test)

        add_executable(cassette-test tests/integration/cassetteTest.cpp)
        target_link_libraries(cassette-test PRIVATE tapefs_dev_support)
        add_test(NAME cassette-speed COMMAND cassette-test)

        set(tapefsCapturedWav "${CMAKE_CURRENT_SOURCE_DIR}/captured.wav" CACHE FILEPATH
            "Optional cassette capture used for clock recovery regression testing"
        )

        if(EXISTS "${tapefsCapturedWav}")
            add_test(NAME captured-recording COMMAND cassette-test "${tapefsCapturedWav}")
        endif()
    endif()
endif()
