SET(SOURCES screens/ui_signup.c
    screens/ui_home.c
    ui.c
    components/ui_comp_hook.c
    ui_helpers.c
    images/ui_img_1_png.c
    images/ui_img_33333_png.c
    images/ui_img_11111_png.c
    images/ui_img_2222_png.c
    images/ui_img_2_png.c
    fonts/ui_font_Font1.c
    fonts/ui_font_Aheiti.c
    fonts/ui_font_hti.c)

add_library(ui ${SOURCES})
