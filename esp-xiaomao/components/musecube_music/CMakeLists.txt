cmake_minimum_required(VERSION 3.16)

set(MUSECUBE_LIB "${CMAKE_CURRENT_LIST_DIR}/lib")

set(MUSECUBE_MP3_SRCS
    ${MUSECUBE_LIB}/MP3/mp3dec.c
    ${MUSECUBE_LIB}/MP3/mp3tabs.c
    ${MUSECUBE_LIB}/MP3/buffers.c
    ${MUSECUBE_LIB}/MP3/bitstream.c
    ${MUSECUBE_LIB}/MP3/dct32.c
    ${MUSECUBE_LIB}/MP3/dequant.c
    ${MUSECUBE_LIB}/MP3/dqchan.c
    ${MUSECUBE_LIB}/MP3/huffman.c
    ${MUSECUBE_LIB}/MP3/hufftabs.c
    ${MUSECUBE_LIB}/MP3/imdct.c
    ${MUSECUBE_LIB}/MP3/polyphase.c
    ${MUSECUBE_LIB}/MP3/scalfact.c
    ${MUSECUBE_LIB}/MP3/stproc.c
    ${MUSECUBE_LIB}/MP3/subband.c
    ${MUSECUBE_LIB}/MP3/trigtabs.c
)

set(MUSECUBE_FLAC_SRCS
    ${MUSECUBE_LIB}/FLAC/foxen-flac.c
)

set(MUSECUBE_AAC_SRCS
    ${MUSECUBE_LIB}/AAC/aacbitstream.c
    ${MUSECUBE_LIB}/AAC/aacbuffers.c
    ${MUSECUBE_LIB}/AAC/aacdec.c
    ${MUSECUBE_LIB}/AAC/aacdecelmnt.c
    ${MUSECUBE_LIB}/AAC/aacdequant.c
    ${MUSECUBE_LIB}/AAC/aacdct4.c
    ${MUSECUBE_LIB}/AAC/aacfft.c
    ${MUSECUBE_LIB}/AAC/aacfilefmt.c
    ${MUSECUBE_LIB}/AAC/aachuffman.c
    ${MUSECUBE_LIB}/AAC/aachufftabs.c
    ${MUSECUBE_LIB}/AAC/aacimdct.c
    ${MUSECUBE_LIB}/AAC/aacnoiseless.c
    ${MUSECUBE_LIB}/AAC/aacpns.c
    ${MUSECUBE_LIB}/AAC/aacsbr.c
    ${MUSECUBE_LIB}/AAC/aacsbrfft.c
    ${MUSECUBE_LIB}/AAC/aacsbrfreq.c
    ${MUSECUBE_LIB}/AAC/aacsbrhfadj.c
    ${MUSECUBE_LIB}/AAC/aacsbrhfgen.c
    ${MUSECUBE_LIB}/AAC/aacsbrhuff.c
    ${MUSECUBE_LIB}/AAC/aacsbrimdct.c
    ${MUSECUBE_LIB}/AAC/aacsbrmath.c
    ${MUSECUBE_LIB}/AAC/aacsbrqmf.c
    ${MUSECUBE_LIB}/AAC/aacsbrside.c
    ${MUSECUBE_LIB}/AAC/aacsbrtabs.c
    ${MUSECUBE_LIB}/AAC/aacstproc.c
    ${MUSECUBE_LIB}/AAC/aactabs.c
    ${MUSECUBE_LIB}/AAC/aactns.c
    ${MUSECUBE_LIB}/AAC/aactrigtabs.c
    ${MUSECUBE_LIB}/AAC/aactrigtabs_fltgen.c
)

set(MUSECUBE_APE_SRCS
    ${MUSECUBE_LIB}/APE/apedecoder.c
    ${MUSECUBE_LIB}/APE/crc.c
    ${MUSECUBE_LIB}/APE/entropy.c
    ${MUSECUBE_LIB}/APE/filter_16_11.c
    ${MUSECUBE_LIB}/APE/filter_32_10.c
    ${MUSECUBE_LIB}/APE/filter_64_11.c
    ${MUSECUBE_LIB}/APE/parser.c
    ${CMAKE_CURRENT_LIST_DIR}/adapter/predictor_esp.c
)

set(MUSECUBE_SRCS
    ${MUSECUBE_MP3_SRCS}
    ${MUSECUBE_FLAC_SRCS}
    ${MUSECUBE_AAC_SRCS}
    ${MUSECUBE_APE_SRCS}
)

idf_component_register(
    SRCS ${MUSECUBE_SRCS}
    INCLUDE_DIRS
        ${CMAKE_CURRENT_LIST_DIR}/include
        ${MUSECUBE_LIB}/MP3
        ${MUSECUBE_LIB}/FLAC
        ${MUSECUBE_LIB}/AAC
        ${MUSECUBE_LIB}/APE
    REQUIRES
        bsp
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE ESP_PLATFORM FX_FLAC_NO_CRC)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unknown-pragmas)

set_source_files_properties(${MUSECUBE_LIB}/FLAC/foxen-flac.c PROPERTIES
    COMPILE_FLAGS "-Wno-unused-const-variable -Wno-maybe-uninitialized"
)
