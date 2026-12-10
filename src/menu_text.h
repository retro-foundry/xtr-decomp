#ifndef XTR_MENU_TEXT_H
#define XTR_MENU_TEXT_H

#include "menu_frontend.h"
#include "callback_state.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XTR_MENU_TEXT_COLUMN = 0x87b718, XTR_MENU_TEXT_ROW = 0x87b71a,
    XTR_MENU_TEXT_STYLE = 0x87b5ca, XTR_MENU_LABEL_STYLE = 0x86e484,
    XTR_MENU_CREDIT_DELAY = 0x8773ee, XTR_MENU_CREDIT_ROW = 0x8773ec,
    XTR_MENU_MEASURE_ENTRY = 0x87b546, XTR_MENU_CENTER_ENTRY = 0x87b55c, XTR_MENU_PRINT_ENTRY = 0x87b570,
    XTR_MENU_FONT_ENTRY = 0x87b5ac, XTR_MENU_CREDITS_ENTRY = 0x86f6be,
};

typedef bool (*XtrMenuGlyph)(void *context, uint8_t ch, uint16_t column, uint16_t row, uint32_t style);

typedef struct {
    uint16_t last_column;
    bool drew;
} XtrMenuText;

typedef struct {
    uint32_t labels, values, heading;
    uint16_t row, count, column, value_column, flags;
} XtrMenuLayout;

typedef struct {
    uint32_t text;
    uint8_t style;
} XtrStyledText;

typedef enum {
    XTR_CREDIT_TEXT, XTR_CREDIT_DELAY, XTR_CREDIT_RESTART,
} XtrCreditStage;

typedef struct {
    XtrCreditStage stage;
    XtrStyledText line;
    uint32_t next_script;
} XtrMenuCredit;

bool xtr_menu_text_length(XtrMenuMemory memory, uint32_t text, uint32_t *length);
uint32_t xtr_menu_select_font(XtrMenuMemory memory, uint16_t font_index);
bool xtr_menu_write_text(XtrMenuMemory memory, uint32_t text, uint16_t col, uint16_t row,
                         uint16_t font_index, XtrMenuGlyph glyph, void *context, XtrMenuText *out);
XtrMenuLayout xtr_menu_layout(XtrMenuMemory memory, uint32_t menu);
XtrStyledText xtr_menu_styled_text(XtrMenuMemory memory, uint32_t label);
XtrMenuCredit xtr_menu_credit_next(XtrMenuMemory memory);
bool xtr_menu_measure_frame(XtrCallbackState *, XtrMenuMemory);
void xtr_menu_center_frame(XtrCallbackState *, XtrMenuMemory);
bool xtr_menu_print_frame(XtrCallbackState *, XtrMenuMemory, XtrMenuGlyph, void *context);
bool xtr_menu_print_literal_frame(XtrCallbackState *, XtrMenuMemory, const char *, XtrMenuGlyph, void *context);

typedef struct { const char *reason; uint32_t address; } XtrMenuTextFault;
XtrMenuTextFault xtr_menu_credits_frame(XtrCallbackState *, XtrMenuMemory, XtrMenuGlyph, void *context);

#ifdef __cplusplus
}
#endif
#endif
