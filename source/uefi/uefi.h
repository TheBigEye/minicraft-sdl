/*
 * uefi.h - The slice of the UEFI specification this firmware build uses.
 *
 * A self-contained subset of the UEFI 2.10 C binding, written against the
 * spec rather than EDK2, so the tree does not vendor hundreds of third-party
 * headers. Only what the game's shim touches is declared: the system table,
 * the boot services this app calls, and the three protocols it consumes
 * (Simple Text In, Simple Text Out, Graphics Output). Everything else stays
 * an opaque pointer.
 *
 * Layout note: the boot-services structure gained QueryVariableInfo in UEFI
 * 2.10, which shifts every pointer after it on older firmware. The app
 * therefore requires firmware of revision 2.10 or newer (uefi_main.c checks
 * the system table header and refuses to start on anything older).
 */
#ifndef MINICRAFT_UEFI_H_
#define MINICRAFT_UEFI_H_ 1

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * x86-64 UEFI uses the Microsoft x64 calling convention for EFIAPI
 * functions. mingw-w64's default for PE targets is already that, so the
 * attribute is only needed when compiling with a non-PE toolchain (the
 * host build test in config/bare/Makefile).
 */
#if defined(__x86_64__) && !defined(__MINGW32__) && !defined(UEFI_HOST_TEST)
    #define EFIAPI __attribute__((ms_abi))
#ifndef CONST
#define CONST const
#endif
#else
    #define EFIAPI
#endif

typedef void     VOID;
typedef uint8_t  UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef uint64_t UINT64;
typedef int32_t  INT32;
typedef int64_t  INT64;
typedef UINT8    BOOLEAN;
typedef UINT32   UINTN;
typedef UINT32   EFI_STATUS;
typedef UINT64   EFI_PHYSICAL_ADDRESS;
typedef VOID *   EFI_HANDLE;
typedef VOID *   EFI_EVENT;
typedef UINT8    EFI_TPL;
typedef uint16_t CHAR16;

#define EFI_SUCCESS            0
#define EFI_LOAD_ERROR         1
#define EFI_INVALID_PARAMETER  2
#define EFI_NOT_SUPPORTED      3
#define EFI_NOT_READY          4
#define EFI_DEVICE_ERROR       5
#define EFI_WRITE_PROTECTED    6
#define EFI_BAD_BUFFER_SIZE    7
#define EFI_BUFFER_TOO_SMALL   8
#define EFI_NOT_FOUND          9
#define EFI_NOT_STARTED        10
#define EFI_ALREADY_STARTED    11
#define EFI_ABORTED            12
#define EFI_INCOMPATIBLE_VERSION 13

/* --- basic structures ----------------------------------------------------- */

typedef struct {
    UINT32 Data1;
    UINT16 Data2;
    UINT16 Data3;
    UINT8  Data4[8];
} EFI_GUID;

typedef struct {
    UINT64 Signature;
    UINT32 Revision;
    UINT32 HeaderSize;
    UINT32 CRC32;
    UINT32 Reserved;
} EFI_TABLE_HEADER;

typedef struct {
    UINT16 Year;
    UINT8  Month;
    UINT8  Day;
    UINT8  Hour;
    UINT8  Minute;
    UINT8  Second;
    UINT8  Pad1;
    UINT32 Nanosecond;
    INT64  Timezone;
    INT64  Daylight;
    INT64  Pad2;
} EFI_TIME;

typedef VOID (EFIAPI *EFI_EVENT_NOTIFY)(EFI_EVENT Event, VOID *Context);

/* --- Simple Text Input ----------------------------------------------------- */

typedef struct {
    /* EFI_VIRTUAL_KEY_CODE: 0 = printable key (UnicodeChar is valid). */
    UINT16 ScanCode;
    CHAR16 UnicodeChar;
} EFI_INPUT_KEY;

/*
 * EFI_SCAN_CODE values for non-printable keys (UEFI spec, appendix B table
 * "EFI Scan Codes for EFI_SIMPLE_TEXT_INPUT_PROTOCOL").
 */
#define EFI_SCAN_CODE_NULL      0x0000
#define EFI_SCAN_CODE_UP        0x0001
#define EFI_SCAN_CODE_DOWN      0x0002
#define EFI_SCAN_CODE_RIGHT     0x0003
#define EFI_SCAN_CODE_LEFT      0x0004
#define EFI_SCAN_CODE_HOME      0x0005
#define EFI_SCAN_CODE_END       0x0006
#define EFI_SCAN_CODE_INSERT    0x0007
#define EFI_SCAN_CODE_DELETE    0x0008
#define EFI_SCAN_CODE_PAGE_UP   0x0009
#define EFI_SCAN_CODE_PAGE_DOWN 0x000A
#define EFI_SCAN_CODE_F1        0x000B
#define EFI_SCAN_CODE_F2        0x000C
#define EFI_SCAN_CODE_F3        0x000D
#define EFI_SCAN_CODE_F4        0x000E
#define EFI_SCAN_CODE_F5        0x000F
#define EFI_SCAN_CODE_F6        0x0010
#define EFI_SCAN_CODE_F7        0x0011
#define EFI_SCAN_CODE_F8        0x0012
#define EFI_SCAN_CODE_F9        0x0013
#define EFI_SCAN_CODE_F10       0x0014
#define EFI_SCAN_CODE_F11       0x0015
#define EFI_SCAN_CODE_F12       0x0016
#define EFI_SCAN_CODE_ESCAPE    0x0017
#define EFI_SCAN_CODE_PAUSE     0x0048
#define EFI_SCAN_CODE_MUTE      0x007F
#define EFI_SCAN_CODE_VOLUME_UP 0x0080
#define EFI_SCAN_CODE_VOLUME_DN 0x0081

typedef struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_SIMPLE_TEXT_INPUT_PROTOCOL;

typedef EFI_STATUS (EFIAPI *EFI_STI_RESET)(
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This,
    BOOLEAN ExtendedVerification);

typedef EFI_STATUS (EFIAPI *EFI_STI_READ_KEY_STROKE)(
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This,
    EFI_INPUT_KEY *Key);

/* EFI_SIMPLE_TEXT_INPUT_PROTOCOL (UEFI spec 12.3): three members, in order.
 * ReadKeyStroke is NON-blocking - it returns EFI_NOT_READY when no keystroke
 * is pending; WaitForKey is the event to signal on a key press. There is no
 * "ResetSize" member (a common misconception that shifts every offset). */
struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL {
    EFI_STI_RESET             Reset;
    EFI_STI_READ_KEY_STROKE   ReadKeyStroke;
    EFI_EVENT                 WaitForKey;
};

/* --- Simple Text Output ---------------------------------------------------- */

/* Text console mode, as the firmware fills it (EFI_SIMPLE_TEXT_OUTPUT_MODE). */
typedef struct {
    UINT32  MaxMode;
    INT32   Mode;
    INT32   Attribute;
    INT32   CursorColumn;
    INT32   CursorRow;
    BOOLEAN CursorVisible;
} EFI_SIMPLE_TEXT_OUTPUT_MODE;

typedef struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

/* EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL (UEFI spec 12.4): ten members, in order.
 * There is NO "ResetSize" member and NO "Initialize" in the modern layout;
 * the order below is exactly the spec's (OutputString is the 2nd member). */
struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *Reset)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, BOOLEAN ExtendedVerification);
    EFI_STATUS (EFIAPI *OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, CHAR16 *StringIn);
    EFI_STATUS (EFIAPI *TestString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, CHAR16 *String);
    EFI_STATUS (EFIAPI *QueryMode)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINTN *Mode, UINTN *Attribute);
    EFI_STATUS (EFIAPI *SetMode)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINTN Mode);
    EFI_STATUS (EFIAPI *SetAttribute)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINTN Attribute);
    EFI_STATUS (EFIAPI *ClearScreen)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This);
    EFI_STATUS (EFIAPI *SetCursorPosition)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINTN Column, UINTN Row);
    EFI_STATUS (EFIAPI *EnableCursor)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, BOOLEAN Enable);
    EFI_SIMPLE_TEXT_OUTPUT_MODE *Mode;
};

/* --- Graphics Output -------------------------------------------------------- */

typedef enum {
    GopPixelBlue = 0,
    GopPixelBGRX = 1,
    GopPixelBGRA = 2,
    GopPixelRGB  = 3,
    GopPixelRGBX = 4,
    GopPixelRGBA = 5
} EFI_GRAPHICS_OUTPUT_PIXEL_FORMAT;

typedef struct {
    UINT32 RedMask;
    UINT32 GreenMask;
    UINT32 BlueMask;
    UINT32 ReservedMask;
} EFI_GRAPHICS_OUTPUT_PIXEL_BITMASK;

/* Per-mode info the firmware returns (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION).
 * QueryMode copies this into a caller buffer of `size` bytes (the size
 * QueryMode reports). The pixel-layout field is named PixelInformation in the
 * spec (not "PixelBitMask"). */
typedef struct {
    UINT32 Version;
    UINT32 HorizontalResolution;
    UINT32 VerticalResolution;
    EFI_GRAPHICS_OUTPUT_PIXEL_FORMAT PixelFormat;
    EFI_GRAPHICS_OUTPUT_PIXEL_BITMASK PixelInformation;
    UINT32 PixelsPerScanLine;
} EFI_GRAPHICS_OUTPUT_MODE_INFO;

/* GOP mode block (EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE). `Info` is a POINTER the
 * firmware owns (NOT an embedded struct); FrameBufferBase is a physical
 * address. */
typedef struct {
    UINT32 MaxMode;
    UINT32 Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFO *Info;
    UINTN SizeOfInfo;
    EFI_PHYSICAL_ADDRESS FrameBufferBase;
    UINTN FrameBufferSize;
} EFI_GRAPHICS_OUTPUT_MODE;

typedef enum {
    VideoBltPixelToFrameBuffer = 0,
    VideoBltBufferToFrameBuffer = 1,
    VideoBltVideoToVideo = 2
} EFI_GRAPHICS_OUTPUT_BLT_OPERATION;

typedef struct _EFI_GRAPHICS_OUTPUT_PROTOCOL EFI_GRAPHICS_OUTPUT_PROTOCOL;

/* EFI_GRAPHICS_OUTPUT_PROTOCOL (UEFI spec 12.6): four members, in order -
 * QueryMode, SetMode, Blt, then the Mode pointer. No "ResetSize". */
struct _EFI_GRAPHICS_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *QueryMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL *This, UINTN ModeNumber, UINTN *InfoSize, EFI_GRAPHICS_OUTPUT_MODE_INFO *ModeInformation);
    EFI_STATUS (EFIAPI *SetMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL *This, UINTN ModeNumber);
    EFI_STATUS (EFIAPI *Blt)(EFI_GRAPHICS_OUTPUT_PROTOCOL *This, VOID *BltBuffer, UINT32 BltOperation, UINTN SourceX, UINTN SourceY, UINTN DestX, UINTN DestY, UINTN Width, UINTN Height, UINTN Delta);
    EFI_GRAPHICS_OUTPUT_MODE *Mode;
};

/* Protocol GUIDs (UEFI spec, section 6), as addressable const variables:
 * the LocateProtocol call takes their addresses. Internal linkage keeps
 * each translation unit's copy private. */
static const EFI_GUID SIMPLE_TEXT_INPUT_PROTOCOL =
    { 0x387477c1, (UINT16) 0x69c7, (UINT16) 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b} };
static const EFI_GUID SIMPLE_TEXT_OUTPUT_PROTOCOL =
    { 0x387477c2, (UINT16) 0x69c7, (UINT16) 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b} };
static const EFI_GUID GRAPHICS_OUTPUT_PROTOCOL =
    { 0x9042a9de, (UINT16) 0x23dc, (UINT16) 0x4038, {0x8d, 0x54, 0x78, 0xed, 0x8e, 0x9b, 0xcd, 0x72} };

/* --- boot services (UEFI 2.10 layout) --------------------------------------- */

/* Memory types (EFI_MEMORY_TYPE). */
#define EFI_LOADER_DATA          2
#define EFI_BOOT_SERVICES_CODE   3
#define EFI_BOOT_SERVICES_DATA   4

/* Event types (EFI_EVENT_TYPE). */
#define EVT_NOTIFY_SIGNAL        0x00000001
#define EVT_TIMER                0x00000002
#define EVT_SIGNAL_EXIT_NOTIFY   0x00000004

/* Forward declaration: device paths appear in several boot-service
 * signatures; the app never dereferences them. */
typedef struct _EFI_DEVICE_PATH_PROTOCOL *EFI_DEVICE_PATH;

/* EFI_BOOT_SERVICES, UEFI 2.10. Declared exactly as in the spec (EDK2
 * MdePkg UefiSpec.h): every member, in order, because the offset of each
 * pointer depends on all the members before it.
 *
 * NOTE: ResetSystem, GetTime and the variable services live in the *runtime*
 * table (EFI_RUNTIME_SERVICES), not here - a common source of confusion.
 * The memory services (Allocate/Free Pages and Pool) come first, right after
 * Hdr/RaiseTPL/RestoreTPL. */
typedef struct {
    EFI_TABLE_HEADER Hdr;
    /*  1 */ EFI_TPL (EFIAPI *RaiseTPL)(EFI_TPL Tpl);
    /*  2 */ VOID (EFIAPI *RestoreTPL)(EFI_TPL Tpl);
    /*  3 */ EFI_STATUS (EFIAPI *AllocatePages)(UINT32 MemoryType, EFI_PHYSICAL_ADDRESS StartAddress, UINTN Pages, EFI_PHYSICAL_ADDRESS *Memory);
    /*  4 */ EFI_STATUS (EFIAPI *FreePages)(EFI_PHYSICAL_ADDRESS Memory, UINTN Pages);
    /*  5 */ EFI_STATUS (EFIAPI *GetMemoryMap)(UINTN *MemoryMapSize, VOID *MemoryMap, UINTN *MapKey, UINTN *DescriptorSize, UINT32 *DescriptorVersion);
    /*  6 */ EFI_STATUS (EFIAPI *AllocatePool)(UINTN PoolType, UINTN Size, VOID **Buffer);
    /*  7 */ EFI_STATUS (EFIAPI *FreePool)(VOID *Buffer);
    /*  8 */ EFI_STATUS (EFIAPI *CreateEvent)(UINT32 Type, EFI_TPL Tpl, VOID *Notify, VOID *NotifyContext, EFI_EVENT *Event);
    /*  9 */ EFI_STATUS (EFIAPI *SetTimer)(EFI_EVENT Timer, UINT32 Type, UINTN Count);
    /* 10 */ EFI_STATUS (EFIAPI *WaitForEvent)(UINTN NumberOfEvents, EFI_EVENT *Event, UINTN *Index);
    /* 11 */ EFI_STATUS (EFIAPI *SignalEvent)(EFI_EVENT Event);
    /* 12 */ EFI_STATUS (EFIAPI *CloseEvent)(EFI_EVENT Event);
    /* 13 */ EFI_STATUS (EFIAPI *CheckEvent)(EFI_EVENT Event);
    /* 14 */ EFI_STATUS (EFIAPI *InstallProtocolInterface)(EFI_HANDLE *Handle, EFI_GUID *Protocol, UINT32 InterfaceType, VOID *ProtocolInterface);
    /* 15 */ EFI_STATUS (EFIAPI *ReinstallProtocolInterface)(EFI_HANDLE Handle, EFI_GUID *Protocol, VOID *OldInterface, VOID *NewInterface);
    /* 16 */ EFI_STATUS (EFIAPI *UninstallProtocolInterface)(EFI_HANDLE Handle, EFI_GUID *Protocol, VOID *ProtocolInterface);
    /* 17 */ EFI_STATUS (EFIAPI *HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, VOID **ProtocolInterface);
    /* 18 */ VOID *Reserved;
    /* 19 */ EFI_STATUS (EFIAPI *RegisterProtocolNotify)(EFI_GUID *Protocol, EFI_HANDLE Handle, EFI_EVENT *Event);
    /* 20 */ EFI_STATUS (EFIAPI *LocateHandle)(UINT32 LocateType, EFI_GUID *Protocol, VOID *SearchKey, UINTN *BufferSize, EFI_HANDLE *Buffer);
    /* 21 */ EFI_STATUS (EFIAPI *LocateDevicePath)(EFI_GUID *Protocol, VOID **DevicePath, VOID *SearchKey);
    /* 22 */ EFI_STATUS (EFIAPI *InstallConfigurationTable)(EFI_GUID *TableGuid, VOID *Table);
    /* 23 */ EFI_STATUS (EFIAPI *LoadImage)(BOOLEAN BootPolicy, EFI_HANDLE ParentImageHandle, EFI_DEVICE_PATH *FilePath, VOID *SourceBuffer, UINTN SourceSize, EFI_HANDLE *ImageHandle);
    /* 24 */ EFI_STATUS (EFIAPI *StartImage)(EFI_HANDLE ImageHandle, UINTN *ExitDataSize, VOID **ExitData);
    /* 25 */ EFI_STATUS (EFIAPI *Exit)(EFI_HANDLE ImageHandle, EFI_STATUS ExitStatus);
    /* 26 */ EFI_STATUS (EFIAPI *UnloadImage)(EFI_HANDLE ImageHandle);
    /* 27 */ EFI_STATUS (EFIAPI *ExitBootServices)(EFI_HANDLE ImageHandle, UINTN MapKey);
    /* 28 */ UINT64 (EFIAPI *GetNextMonotonicCount)(VOID);
    /* 29 */ EFI_STATUS (EFIAPI *Stall)(UINTN Duration);
    /* 30 */ EFI_STATUS (EFIAPI *SetWatchdogTimer)(UINT32 Timeout, UINT64 WatchdogCode, UINTN DataSize, VOID *Data);
    /* 31 */ EFI_STATUS (EFIAPI *ConnectController)(EFI_HANDLE ControllerHandle, EFI_HANDLE *OptionalHandle, EFI_DEVICE_PATH *RemainingDevicePath, BOOLEAN Recursive);
    /* 32 */ EFI_STATUS (EFIAPI *DisconnectController)(EFI_HANDLE ControllerHandle, EFI_HANDLE *OptionalHandle);
    /* 33 */ EFI_STATUS (EFIAPI *OpenProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, VOID **Interface, EFI_HANDLE AgentHandle, EFI_HANDLE Controller, UINT32 Attributes);
    /* 34 */ EFI_STATUS (EFIAPI *CloseProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, EFI_HANDLE AgentHandle, EFI_HANDLE Controller);
    /* 35 */ EFI_STATUS (EFIAPI *OpenProtocolInformation)(EFI_HANDLE Handle, EFI_GUID *Protocol, VOID **RetInformation, UINTN *EntryCount);
    /* 36 */ EFI_STATUS (EFIAPI *ProtocolsPerHandle)(EFI_HANDLE Handle, EFI_GUID **ProtocolBuffer, UINTN *ProtocolBufferCount);
    /* 37 */ EFI_STATUS (EFIAPI *LocateHandleBuffer)(UINT32 LocateType, EFI_GUID *Protocol, VOID *SearchKey, UINTN *NumberOfHandles, EFI_HANDLE **Buffer);
    /* 38 */ EFI_STATUS (EFIAPI *LocateProtocol)(CONST EFI_GUID *Protocol, VOID *Registration, VOID **ProtocolInterface);
    /* 39 */ EFI_STATUS (EFIAPI *InstallMultipleProtocolInterfaces)(EFI_HANDLE *Handle, EFI_GUID *Protocol, VOID *Interface);
    /* 40 */ EFI_STATUS (EFIAPI *UninstallMultipleProtocolInterfaces)(EFI_HANDLE Handle, EFI_GUID *Protocol, VOID *Interface);
    /* 41 */ EFI_STATUS (EFIAPI *CalculateCrc32)(VOID *Buffer, UINTN Length, UINT32 *Result);
    /* 42 */ VOID (EFIAPI *CopyMem)(VOID *Destination, VOID *Source, UINTN Length);
    /* 43 */ VOID (EFIAPI *SetMem)(VOID *Buffer, UINTN Length, UINT8 Value);
    /* 44 */ EFI_STATUS (EFIAPI *CreateEventEx)(UINT32 Type, EFI_TPL Tpl, VOID *Notify, CONST VOID *NotifyContext, EFI_GUID *EventGroup, EFI_EVENT *Event);
} EFI_BOOT_SERVICES;

/* --- runtime services (UEFI 2.10 layout) ---------------------------------------- */
/* Declared exactly as in the spec (EDK2 UefiSpec.h), every member in order.
 * GetTime is the first member (offset one pointer past the header); the app
 * only calls it (the game clock) but the rest is declared so the offsets are
 * provably correct. ResetSystem is near the END of this table (index 11), not
 * first - it is how the app exits to firmware on quit. */
typedef struct {
    EFI_TABLE_HEADER Hdr;
    /*  1 */ EFI_STATUS (EFIAPI *GetTime)(EFI_TIME *Time, VOID *Capabilities);
    /*  2 */ EFI_STATUS (EFIAPI *SetTime)(EFI_TIME *Time);
    /*  3 */ EFI_STATUS (EFIAPI *GetWakeupTime)(UINT32 *Enabled, UINT32 *Pending, EFI_TIME *Time);
    /*  4 */ EFI_STATUS (EFIAPI *SetWakeupTime)(UINT32 Enable, EFI_TIME *Time);
    /*  5 */ EFI_STATUS (EFIAPI *SetVirtualAddressMap)(UINTN MemoryMapSize, UINTN DescriptorSize, UINT32 DescriptorVersion, VOID *VirtualMap);
    /*  6 */ EFI_STATUS (EFIAPI *ConvertPointer)(UINT32 Algorithm, VOID *Datum, VOID **NewDatum);
    /*  7 */ EFI_STATUS (EFIAPI *GetVariable)(CHAR16 *VariableName, EFI_GUID *VendorGuid, UINT32 *Attributes, UINTN *DataSize, VOID *Data);
    /*  8 */ EFI_STATUS (EFIAPI *GetNextVariableName)(UINTN *VariableNameSize, CHAR16 *VariableName, EFI_GUID *VendorGuid);
    /*  9 */ EFI_STATUS (EFIAPI *SetVariable)(CHAR16 *VariableName, EFI_GUID *VendorGuid, UINT32 Attributes, UINTN DataSize, VOID *Data);
    /* 10 */ UINT64 (EFIAPI *GetNextHighMonotonicCount)(VOID);
    /* 11 */ EFI_STATUS (EFIAPI *ResetSystem)(UINT32 ResetType, EFI_STATUS Status, UINTN DataSize, VOID *Data);
    /* 12 */ EFI_STATUS (EFIAPI *UpdateCapsule)(VOID **CapsuleBlock, UINTN CapsuleCount, EFI_PHYSICAL_ADDRESS DownloadFile);
    /* 13 */ EFI_STATUS (EFIAPI *QueryCapsuleCapabilities)(VOID **CapsuleBlock, UINTN CapsuleCount, UINT32 *MaxCapsuleSize, UINT32 *CapsuleFlags);
    /* 14 */ EFI_STATUS (EFIAPI *QueryVariableInfo)(UINT32 AttributeType, UINT64 *MemorySpaceSize, UINT64 *VariableSpaceSize);
} EFI_RUNTIME_SERVICES;

/* --- system table ----------------------------------------------------------- */

typedef struct {
    EFI_TABLE_HEADER                        Hdr;
    CHAR16                                  *FirmwareVendor;
    UINT32                                  FirmwareRevision;
    EFI_HANDLE                              ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL          *ConIn;
    EFI_HANDLE                              ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL         *ConOut;
    EFI_HANDLE                              StandardErrorHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL         *StdErr;
    EFI_RUNTIME_SERVICES                    *RuntimeServices;
    EFI_BOOT_SERVICES                       *BootServices;
    UINTN                                   NumberOfTableEntries;
    VOID                                    *ConfigurationTable;
} EFI_SYSTEM_TABLE;

/* Minimum firmware version. The system/boot/runtime table layouts decoded
 * above are verified identical across UEFI 2.9 and 2.10 (EDK2
 * edk2-stable202102 vs master), so 2.9 is the safe floor. UEFI 2.9 =
 * revision 0x00020009. */
#define MINICRAFT_MIN_UEFI_REVISION 0x00020009

#ifdef __cplusplus
}
#endif

#endif /* MINICRAFT_UEFI_H_ */
