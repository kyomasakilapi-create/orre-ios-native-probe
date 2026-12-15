#ifndef ORRE_XD_RESUME_STAGES_H
#define ORRE_XD_RESUME_STAGES_H

#ifdef __cplusplus
extern "C" {
#endif

enum { ORRE_FIELD_TITLE = 1, ORRE_FIELD_CARD, ORRE_FIELD_MENU, ORRE_FIELD_HANDOFF, ORRE_FIELD_ENTRY };
enum {
    ORRE_RESUME_BOOT, ORRE_RESUME_LOGO, ORRE_RESUME_WARNING, ORRE_RESUME_TITLE,
    ORRE_RESUME_CARD, ORRE_RESUME_CARD_ACK, ORRE_RESUME_CARD_RETURN, ORRE_RESUME_MENU_ANIMATION, ORRE_RESUME_MENU,
    ORRE_RESUME_DATA_PREPARE, ORRE_RESUME_DATA, ORRE_RESUME_TRANSITION, ORRE_RESUME_MOVEMENT,
    ORRE_RESUME_VERIFY, ORRE_RESUME_STAGE_COUNT
};
enum {
    ORRE_RESUME_PROGRESS, ORRE_RESUME_PRESS_A, ORRE_RESUME_ACCEPT_A, ORRE_RESUME_ENABLED,
    ORRE_RESUME_MANUAL_AT_STAGE
};

unsigned orre_xd_field_resume_auto(unsigned event, unsigned stage);
unsigned orre_xd_field_pending(void);
int orre_xd_resume_fast_active(void);
void orre_xd_startup_diagnostic(const char *message);
unsigned orre_xd_field_phase(unsigned phase);
void orre_xd_field_card_event(int completed, int result);
void orre_xd_field_card_prompt(int kind);
void orre_xd_field_new_game(void);

#ifdef __cplusplus
}
#endif
#endif
