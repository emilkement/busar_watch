file(GLOB FONT_SRCS "../ui/fonts/*.c")
idf_component_register(
    SRCS "main.c" "../core/power_fsm.c" "../core/power_hw.c" "../bsp/battery.c" "../ui/ui_bringup.c" ${FONT_SRCS}
    INCLUDE_DIRS "." "../bsp" "../core" "../ui"
)
