cmake_minimum_required(VERSION 3.13)

include(cmake/parrotcart.cmake)
project(jr_pac_man C CXX ASM)
parrotcart_init()

set(BUILD_EPOCH 1795910400)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

# The picture (src/jrpic.h): the whole maze at half size (HALF, the
# plugin's own), at the screen's width (WIDE, a test build), or 0.1.1's
# three fixed views (VIEWS)
set(JR_PICTURE HALF CACHE STRING "HALF, WIDE or VIEWS")
if(JR_PICTURE STREQUAL "VIEWS")
    set(JR_PICTURE_DEF JRPIC_VIEWS=1)
elseif(JR_PICTURE STREQUAL "WIDE")
    set(JR_PICTURE_DEF JRPIC_WHOLE=2)
else()
    set(JR_PICTURE_DEF JRPIC_WHOLE=1)
endif()

add_executable(jr_pac_man
    src/main.c src/jrgame.c src/jr.c src/jrgfx.c src/jrpic.c src/jrwhole.c src/jractors.c src/jrdips.c
    ${PARROTCART_DIR}/lib/wsg/wsg.c ${PARROTCART_DIR}/lib/resnet/resnet.c ${PARROTCART_DIR}/lib/scalen/scalen.c
    ${PARROTCART_DIR}/lib/arcade/arclist.c ${PARROTCART_DIR}/lib/arcade/arcdac.c
    ${PARROTCART_DIR}/lib/arcade/arcscreen.c ${PARROTCART_DIR}/lib/arcade/arcroms.c
    ${PARROTCART_SDK}/sdk/swzip.c)
parrotcart_frames(jr_pac_man BACK_TO_BACK CONTROLLER2)
cvcart_features(jr_pac_man PADS CARD)
# the board and the picture's hot loops: -O3, and each file's variables from one base
set_source_files_properties(src/jr.c src/jrpic.c src/jrwhole.c ${PARROTCART_DIR}/lib/wsg/wsg.c
    PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections")
target_compile_definitions(jr_pac_man PRIVATE Z80_NO_TRACE ${JR_PICTURE_DEF})
cvcart_plugin(jr_pac_man ID parrotcart.jrpacman NAME "Jr. Pac-Man" VERSION 0.1.7 BY "Parrot Cart"
              ICON src/icon.txt README README.md FILE JRPACMAN.CVP
              NEEDS /ARCADE/jrpacman.zip USES dips)
