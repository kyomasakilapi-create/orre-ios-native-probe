#import <Foundation/Foundation.h>
#include "disc_reader.h"
#include "xd_field_save.h"

#ifdef __cplusplus
extern "C" {
#endif

@interface OrreXdFieldSlot : NSObject
@property(nonatomic, readonly) NSData *state;
@property(nonatomic, readonly) uint32_t floorID;
@property(nonatomic, readonly) uint32_t seed;
@end

NSURL *OrreXdFieldSlotURL(NSURL *root, NSUInteger slot);
BOOL OrreXdFieldSlotWrite(NSURL *root, NSUInteger slot, const OrreDiscRevision *disc, uint32_t build,
                          uint32_t floorID, uint32_t seed, NSData *state, NSError **error);
OrreXdFieldSlot *OrreXdFieldSlotRead(NSURL *root, NSUInteger slot, const OrreDiscRevision *disc,
                                    uint32_t build, NSError **error);

#ifdef __cplusplus
}
#endif
