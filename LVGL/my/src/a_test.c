#include "a_test.h"
#include "lvgl/lvgl.h"
#include "lvgl/demos/lv_demos.h"
#include "lv_drivers/display/fbdev.h"
#include "lv_drivers/indev/evdev.h"


void img_show(void)
{
    lv_obj_t *img=lv_img_create(lv_scr_act());
    lv_img_set_src(img, "A:img/screenshot1.png");
    lv_obj_set_pos(img, 500, 0);
    // lv_obj_set_pos(img, 0, 0);
    // lv_obj_set_size(img, 400, 300);

    lv_obj_t *gif = lv_gif_create(lv_scr_act());
    lv_gif_set_src(gif, "A:img/screenshot1.gif");
    lv_obj_set_pos(gif, 0, 0);

    LV_IMG_DECLARE(test_img);
    lv_obj_t *img2 = lv_img_create(lv_scr_act());
    lv_img_set_src(img2, &test_img);
    lv_obj_set_pos(img2, 0, 280);


}

void a_example(void)
{

    lv_obj_t * obj = lv_obj_create(lv_scr_act());
    lv_obj_set_width(obj, 300);
    lv_obj_set_height(obj, 200);
    lv_obj_set_pos(obj, 0, 0);
    // 填充颜色
    lv_obj_set_style_bg_color(obj, lv_palette_main(LV_PALETTE_RED), 0);

    // 进度条
    lv_obj_t * bar = lv_bar_create(obj);
    lv_obj_set_size(bar, 150, 20);
    lv_obj_center(bar);
    lv_bar_set_value(bar, 50, LV_ANIM_ON);
}
void a_example2(void)
{
    lv_obj_t * obj1;
    obj1 = lv_obj_create(lv_scr_act());
    lv_obj_set_width(obj1, 300);
    lv_obj_set_height(obj1, 400);
    lv_obj_set_pos(obj1, 0, 200);
    // 填充颜色
    lv_obj_set_style_bg_color(obj1, lv_palette_main(LV_PALETTE_PINK), 0);
    // 圆弧
    lv_obj_t * arc = lv_arc_create(obj1);
    lv_obj_set_size(arc, 150, 150);
    lv_arc_set_range(arc, 0, 180);
    lv_arc_set_value(arc, 50);
    lv_obj_center(arc);


    //文本
    lv_obj_t * label = lv_label_create(obj1);
    lv_label_set_text(label, "hello lvgl");
    lv_obj_set_pos(label, 150, 50);
    lv_obj_align_to(label, arc, LV_ALIGN_OUT_TOP_MID, 0, -10);
    lv_obj_set_style_text_color(label, lv_color_hex(0x0000FF), LV_STATE_DEFAULT);
}
// 按钮事件
void a_eve(lv_event_t *e)
{
    // 点击事件
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *btn = lv_event_get_target(e);
    if(code == LV_EVENT_CLICKED)
    {
        static uint8_t cnt = 0;
        cnt++;
         lv_obj_t * label = lv_obj_get_child(btn, 0);
        lv_label_set_text_fmt(label, "Button: %d", cnt);
    }
    
}
// 按键矩阵事件
static void event_handler(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * obj = lv_event_get_target(e);
    if(code == LV_EVENT_VALUE_CHANGED) {
        uint32_t id = lv_btnmatrix_get_selected_btn(obj);
        const char * txt = lv_btnmatrix_get_btn_text(obj, id);

        LV_LOG_USER("%s was pressed\n", txt);
    }
}

static const char *btn_map[]={"1", "2", "3", "4", "5", "\n",
                                  "6", "7", "8", "9", "0", "\n",
                                  "Action1", "Action2", ""};

static void test_event(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * btn = lv_event_get_target(e);
    int * data = lv_event_get_user_data(e);
    static uint8_t cnt = 0;
    if(code == LV_EVENT_CLICKED)
    {
        cnt++;
        if(cnt % 2 == 0)
        {
            lv_obj_set_style_bg_color(btn, lv_palette_main(LV_PALETTE_BLUE), 0);
        }
        else
        {
            lv_obj_set_style_bg_color(btn, lv_palette_main(LV_PALETTE_RED), 0);
        }
        printf("%d\n", *data) ;
    }


}
void a_example3(void)
{
    lv_obj_t * obj2;
    obj2 = lv_obj_create(lv_scr_act());
    lv_obj_set_width(obj2, 724);
    lv_obj_set_height(obj2, 600);
    lv_obj_set_pos(obj2, 300, 0);
    // 填充颜色
    lv_obj_set_style_bg_color(obj2, lv_palette_main(LV_PALETTE_GREEN), 0);

    // 按钮
    lv_obj_t * btn = lv_btn_create(obj2);
    lv_obj_set_size(btn, 100, 50);
    lv_obj_set_pos(btn, 0, 0);
    lv_obj_set_style_bg_color(btn, lv_palette_main(LV_PALETTE_ORANGE), 0);

    // 按键内容
    lv_obj_t * label = lv_label_create(btn);
    lv_label_set_text(label, "button");
    lv_obj_center(label);
    lv_obj_set_style_text_color(label, lv_color_hex(0xFF0000), LV_STATE_DEFAULT);

    // 按钮2 添加事件
    lv_obj_t * btn2 = lv_btn_create(obj2);
    lv_obj_set_size(btn2, 100, 50);
    lv_obj_set_pos(btn2, 110, 0);
    lv_obj_set_style_bg_color(btn2, lv_palette_main(LV_PALETTE_RED), 0);
    // 按键内容
    lv_obj_t * label2 = lv_label_create(btn2);
    lv_label_set_text(label2, "button2");
    lv_obj_center(label2);
    // 默认蓝色
    lv_obj_set_style_text_color(label2, lv_color_hex(0x0000FF), LV_STATE_DEFAULT);
    // 打开事件
    lv_obj_add_event_cb(btn2, a_eve, LV_EVENT_ALL, NULL);

    //开关
    lv_obj_t * swt = lv_switch_create(obj2);
    lv_obj_set_size(swt, 100, 50);
    lv_obj_set_pos(swt, 0,60);
    lv_obj_set_style_bg_color(swt, lv_palette_main(LV_PALETTE_BLUE), 0);
    lv_obj_set_style_bg_opa(swt, LV_OPA_50, 0);

    

    //按键矩阵
    // lv_obj_t * btn_m=lv_btnmatrix_create(obj2);
    // lv_obj_t * btnm1 = lv_btnmatrix_create(btn_m);
    // lv_obj_set_pos(btnm1, 300, 100);
    // lv_btnmatrix_set_map(btnm1, btn_map);
    // lv_btnmatrix_set_btn_width(btnm1, 10, 2);        /*Make "Action1" twice as wide as "Action2"*/
    // lv_btnmatrix_set_btn_ctrl(btnm1, 10, LV_BTNMATRIX_CTRL_CHECKABLE);
    // lv_btnmatrix_set_btn_ctrl(btnm1, 11, LV_BTNMATRIX_CTRL_CHECKED);
    // lv_obj_align(btnm1, LV_ALIGN_CENTER, 0, 0);
    // lv_obj_add_event_cb(btnm1, event_handler, LV_EVENT_ALL, NULL);


    // 复选框
    lv_obj_t * obj_cb = lv_obj_create(obj2);
    lv_obj_set_pos(obj_cb, 250, 0);
    lv_obj_set_size(obj_cb, 150, 200);
    lv_obj_set_style_bg_color(obj_cb, lv_palette_main(LV_PALETTE_BLUE), 0);
    lv_obj_set_flex_flow(obj_cb, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj_cb, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);

    lv_obj_t * cbb = lv_checkbox_create(obj_cb);

    lv_obj_t * cb;
    cb = lv_checkbox_create(obj_cb);
    lv_checkbox_set_text(cb, "Apple");
    //lv_obj_add_event_cb(cb, event_handler, LV_EVENT_ALL, NULL);

    cb = lv_checkbox_create(obj_cb);
    lv_checkbox_set_text(cb, "Banana");
    lv_obj_add_state(cb, LV_STATE_CHECKED);
    //lv_obj_add_event_cb(cb, event_handler, LV_EVENT_ALL, NULL);

    cb = lv_checkbox_create(obj_cb);
    lv_checkbox_set_text(cb, "Lemon");
    lv_obj_add_state(cb, LV_STATE_DISABLED);
    //lv_obj_add_event_cb(cb, event_handler, LV_EVENT_ALL, NULL);

    cb = lv_checkbox_create(obj_cb);
    lv_obj_add_state(cb, LV_STATE_CHECKED | LV_STATE_DISABLED);
    lv_checkbox_set_text(cb, "Melon\nand a new line");
    //lv_obj_add_event_cb(cb, event_handler, LV_EVENT_ALL, NULL);

    lv_obj_update_layout(obj_cb);


    lv_obj_t * obj_cb_center = lv_obj_create(obj2);
    lv_obj_set_pos(obj_cb_center, 0, 205);
    lv_obj_set_size(obj_cb_center, 400, 350);
    lv_obj_set_style_bg_color(obj_cb_center, lv_palette_main(LV_PALETTE_BLUE), 0);
    
    static int arr[3]={11,22,33};

    for(uint8_t i = 0; i < 3; i++){
        lv_obj_t * ob=lv_obj_create(obj_cb_center);
        lv_obj_set_pos(ob, 0, i*100);
        lv_obj_set_size(ob, 100, 100);
        lv_obj_set_style_bg_color(ob, lv_palette_main(LV_PALETTE_BLUE), 0);
        
        lv_obj_t * table = lv_label_create(ob);
        lv_label_set_text_fmt(table, "%d", arr[i]);
        //lv_obj_align_to(table, ob, LV_ALIGN_CENTER, 0, 0);//居中对齐
        lv_obj_center(table);

        lv_obj_add_event_cb(ob, test_event, LV_EVENT_CLICKED, &arr[i]);
    }

}



