/* od_proto_29.h -- protocol 2.9 / structs 2.15 names used before that header is vendored.
 *
 * Every value here is fixed by the protocol decision of 2026-12-01 and is spelled exactly as the
 * canonical header spells it. Each one is guarded, so vendoring the 2.9 header makes this file a
 * no-op; delete it then. */
#ifndef OD_PROTO_29_H
#define OD_PROTO_29_H

#include "opendisplay_protocol.h"
#include "opendisplay_structs.h"

/* ManufacturerData (0x02) byte 16 firmware_flags. */
#ifndef OD_FW_FLAG_THIRD_PARTY
#define OD_FW_FLAG_THIRD_PARTY       (1u << 0)
#endif
#ifndef OD_FW_FLAG_CONFIG_READ_ONLY
#define OD_FW_FLAG_CONFIG_READ_ONLY  (1u << 1)
#endif

/* CONFIG_WRITE / CONFIG_CHUNK NACK data byte: the stored config is locked read-only. */
#ifndef OD_ERR_CONFIG_READ_ONLY
#define OD_ERR_CONFIG_READ_ONLY      0x02u
#endif

/* READ_IDENT fw_target values. */
#ifndef OD_IDENT_TARGET_TELINK
#define OD_IDENT_TARGET_TELINK       0x06u
#endif
#ifndef OD_IDENT_TARGET_THIRD_PARTY
#define OD_IDENT_TARGET_THIRD_PARTY  0x80u
#endif

/* DisplayPanelHead (0xB1) panel_flags bit 2: code_map is a valid GRAY4 level -> code map. */
#ifndef OD_PANEL_FLAG_GRAY4_MAP
#define OD_PANEL_FLAG_GRAY4_MAP      (1u << 2)
#endif

#endif /* OD_PROTO_29_H */
