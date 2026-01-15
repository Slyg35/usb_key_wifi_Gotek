# Generated Cmake Pico project file

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(PICO_SDK_PATH ${CMAKE_CURRENT_LIST_DIR}/pico-sdk)
set(PICO_EXTRAS_PATH ${CMAKE_CURRENT_LIST_DIR}/pico-extras)
# Initialise pico_sdk from installed location
# (note this can come from environment, CMake cache etc)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.2.0-a4)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico_w CACHE STRING "Board type")

# Pull in Raspberry Pi Pico SDK (must be before project)
# Importation du SDK (utilise le chemin PICO_SDK_PATH défini plus haut)
include(${PICO_SDK_PATH}/pico_sdk_init.cmake)

# Importation de PICO-EXTRAS (si vous en avez besoin pour des fonctions avancées)
if (EXISTS "${PICO_EXTRAS_PATH}/pico_extras_import.cmake")
    include("${PICO_EXTRAS_PATH}/pico_extras_import.cmake")
endif()

project(Module_Wifi_Gotek C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# Add executable. Default name is the project name, version 0.1


add_executable(Module_Wifi_Gotek
    src/main.c
    src/fsdata_custom.c
    src/usb_descriptors.c
)

pico_set_program_name(Module_Wifi_Gotek "Module_Wifi_Gotek")
pico_set_program_version(Module_Wifi_Gotek "0.1")

# Generate PIO header
pico_generate_pio_header(Module_Wifi_Gotek ${CMAKE_CURRENT_LIST_DIR}/src/blink.pio)


# Add the standard include files to the build
target_include_directories(Module_Wifi_Gotek PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}
        ${CMAKE_CURRENT_LIST_DIR}/src
     )



# Add any user requested libraries
target_link_libraries(Module_Wifi_Gotek 
        pico_stdlib
        pico_cyw43_arch_lwip_threadsafe_background
        pico_multicore
        pico_unique_id
        hardware_flash
        hardware_sync
        tinyusb_device
        tinyusb_board
        hardware_spi
        hardware_clocks
        hardware_gpio
        
)

# Activer le serveur HTTP lwIP
target_compile_definitions(Module_Wifi_Gotek PRIVATE
    PICO_CYW43_ARCH_THREADSAFE_BACKGROUND=1
    LWIP_HTTPD_CGI=0
    LWIP_HTTPD_CGI_SSI=0
    HTTPD_ENABLE_HTTPS=0    
)


pico_enable_stdio_uart(Module_Wifi_Gotek 0)
pico_enable_stdio_usb(Module_Wifi_Gotek 0)
pico_add_extra_outputs(Module_Wifi_Gotek)

# --- DEPLACEMENT DU FICHIER UF2 A LA RACINE ---
add_custom_command(TARGET Module_Wifi_Gotek POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy 
        ${CMAKE_CURRENT_BINARY_DIR}/Module_Wifi_Gotek.uf2 
        ${CMAKE_CURRENT_LIST_DIR}/Module_Wifi_Gotek.uf2
    COMMENT "Copie du fichier UF2 vers la racine du projet..."
)
