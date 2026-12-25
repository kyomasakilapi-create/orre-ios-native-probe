#import <UIKit/UIKit.h>
#import "disc_import.h"

#ifdef __cplusplus
extern "C" {
#endif
extern NSString *const OrreAudioInSilentModeSetting;
extern NSString *const OrreAudioPrioritizeOthersSetting;
extern NSString *const OrreRenderScaleSetting;
extern NSString *const OrreRenderAnisotropySetting;
extern NSString *const OrreRenderMsaaSetting;
extern NSString *const OrreRenderOptimizeSetting;
extern NSString *const OrreRenderAutoSetting;
BOOL orre_configure_audio_category(BOOL playInSilentMode, BOOL prioritizeOthers, NSError **error);
UIViewController *orre_create_xd_retail_view(OrreDiscStore *store, BOOL diagnostics);
UIViewController *orre_create_colosseum_boot_view(OrreDiscStore *store, BOOL diagnostics);
UIViewController *orre_load_xd_field_slot(OrreDiscStore *store, BOOL diagnostics, NSUInteger slot);
NSString *orre_xd_last_boot_message(void);
BOOL orre_xd_has_unfinished_boot(void);
UIViewController *orre_create_xd_boot_log_view(void);
#ifdef __cplusplus
}
#endif
