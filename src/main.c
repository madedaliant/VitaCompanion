#include <stdio.h>
#include <string.h>

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <vita2d.h>
#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/ime_dialog.h>
#include <psp2/sysmodule.h>

#include "database.h"

#define SCREEN_WIDTH  960
#define SCREEN_HEIGHT 544

#define COLOR_BG       RGBA8(15, 24, 42, 255)
#define COLOR_PANEL    RGBA8(25, 39, 62, 255)
#define COLOR_SELECTED RGBA8(43, 78, 115, 255)
#define COLOR_ACCENT   RGBA8(76, 166, 255, 255)
#define COLOR_WHITE    RGBA8(245, 248, 255, 255)
#define COLOR_MUTED    RGBA8(151, 171, 198, 255)
#define COLOR_GREEN    RGBA8(90, 210, 140, 255)
#define COLOR_YELLOW   RGBA8(245, 190, 80, 255)
#define COLOR_RED      RGBA8(235, 100, 100, 255)
#define COLOR_BORDER   RGBA8(56, 76, 103, 255)

#define HOME_COUNT 4
#define LIST_VISIBLE 3

typedef enum {
    PAGE_HOME,
    PAGE_APPLICATIONS,
    PAGE_APP_DETAIL,
    PAGE_RECORDS,
    PAGE_RECORD_DETAIL,
    PAGE_SETTINGS,
    PAGE_ADD_APPLICATION,
    PAGE_EDIT_APPLICATION,
    PAGE_DELETE_CONFIRM,
    PAGE_ADD_RECORD,
    PAGE_DATABASE_ERROR,
    PAGE_DELETE_RECORD_CONFIRM
} Page;

static const char *homeMenu[HOME_COUNT] = {
    "Applications",
    "Add Application",
    "Compatibility Records",
    "About"
};

static Page currentPage = PAGE_HOME;
static int homeSelected = 0;
static int appSelected = 0;
static int recordSelected = 0;

/* Add Application form draft (not saved until Save is selected). */
static HomebrewApp draftApp;
static HomebrewApp originalApp;
static int editingApplication = 0;
static int formSelected = 0;
static const int FORM_ITEM_COUNT = 6;
static char formMessage[96] = "";

static int deleteConfirmSelected = 0;
static char deleteMessage[96] = "";

static CompatibilityRecord draftRecord;
static CompatibilityRecord originalRecord;
static int editingCompatibilityRecord = 0;
static int recordWasEdited = 0;
static int recordFormSelected = 0;
static int recordAppIndex = 0;
static int recordStatusIndex = 0;
static char recordFormMessage[96] = "";
static int recordDeleteConfirmSelected = 1; /* Cancel first */
static char recordDeleteMessage[96] = "";
static const char *recordStatuses[] = {
    "Compatible", "Playable", "Working",
    "Not Tested", "Incompatible", "Unknown"
};
#define RECORD_STATUS_COUNT 6
#define RECORD_FORM_ITEM_COUNT 6

/* Database initialization status */
static int databaseReady = 0;

/* ------------------------------------------------------------------------- */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------- */

static const char *getApplicationNameById(int appId);

static void drawText(
    vita2d_pgf *font,
    float x,
    float y,
    unsigned int color,
    float scale,
    const char *text
) {
    if (text == NULL) {
        text = "";
    }

    vita2d_pgf_draw_text(font, x, y, color, scale, text);
}

static int getAppCount(void) {
    int count = databaseGetAppCount();

    if (count < 0) {
        return 0;
    }

    return count;
}

static int getRecordCount(void) {
    int count = databaseGetRecordCount();

    if (count < 0) {
        return 0;
    }

    return count;
}

/* Keep the selected item within the current database bounds. */
static void clampSelections(void) {
    int appCount = getAppCount();
    int recordCount = getRecordCount();

    if (appCount <= 0) {
        appSelected = 0;
    } else if (appSelected >= appCount) {
        appSelected = appCount - 1;
    }

    if (recordCount <= 0) {
        recordSelected = 0;
    } else if (recordSelected >= recordCount) {
        recordSelected = recordCount - 1;
    }
}

static const char *getAppCompatibility(int appId) {
    int count = getRecordCount();

    /* Use the first matching record available from the database. */
    for (int i = 0; i < count; i++) {
        const CompatibilityRecord *record =
            databaseGetRecord(i);

        if (record != NULL && record->app_id == appId) {
            if (record->status[0] != '\0') {
                return record->status;
            }
        }
    }

    return "No Record";
}

static unsigned int getStatusColor(const char *status) {
    if (status == NULL) {
        return COLOR_MUTED;
    }

    if (strcmp(status, "Compatible") == 0 ||
        strcmp(status, "Working") == 0 ||
        strcmp(status, "Playable") == 0) {
        return COLOR_GREEN;
    }

    if (strcmp(status, "Not Tested") == 0 ||
        strcmp(status, "No Record") == 0 ||
        strcmp(status, "Unknown") == 0) {
        return COLOR_YELLOW;
    }

    return COLOR_RED;
}

/* ------------------------------------------------------------------------- */
/* Keyboard function thing                                                                      */
/* ------------------------------------------------------------------------- */

static int readImeText(
    const SceWChar16 *title,
    char *output,
    size_t outputSize
) {
    if (output == NULL || outputSize == 0) {
        return -1;
    }

    SceWChar16 input[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1] = {0};
    SceImeDialogParam param;

    sceImeDialogParamInit(&param);

    param.supportedLanguages = SCE_IME_LANGUAGE_ENGLISH;
    param.languagesForced = SCE_FALSE;
    param.type = SCE_IME_TYPE_DEFAULT;
    param.option = 0;

    param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
    param.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_WITH_CLEAR;

    param.title = title;
    param.maxTextLength = SCE_IME_DIALOG_MAX_TEXT_LENGTH;
    param.initialText = (SceWChar16 *)u"";
    param.inputTextBuffer = input;

    if (sceImeDialogInit(&param) < 0) {
        return -1;
    }

    /* Update the Vita system keyboard while it is open. */
    while (sceImeDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) {
        vita2d_common_dialog_update();
        sceKernelDelayThread(16667);
    }

    if (sceImeDialogGetStatus() != SCE_COMMON_DIALOG_STATUS_FINISHED) {
        sceImeDialogTerm();
        return -1;
    }

    SceImeDialogResult result = {0};
    sceImeDialogGetResult(&result);
    sceImeDialogTerm();

    /* User pressed Cancel. */
    if (result.button != SCE_IME_DIALOG_BUTTON_ENTER) {
        return 1;
    }

    /*
     * Convert the IME UTF-16 text to UTF-8.
     * The database fields use char arrays.
     */
    size_t out = 0;

    for (size_t i = 0; input[i] != 0; i++) {
        unsigned int cp = input[i];

        /* Combine UTF-16 surrogate pair if present. */
        if (cp >= 0xD800 && cp <= 0xDBFF &&
            input[i + 1] >= 0xDC00 &&
            input[i + 1] <= 0xDFFF) {

            cp = 0x10000 +
                 ((cp - 0xD800) << 10) +
                 (input[i + 1] - 0xDC00);

            i++;
        }

        char bytes[4];
        size_t length;

        if (cp <= 0x7F) {
            bytes[0] = (char)cp;
            length = 1;
        } else if (cp <= 0x7FF) {
            bytes[0] = 0xC0 | (cp >> 6);
            bytes[1] = 0x80 | (cp & 0x3F);
            length = 2;
        } else if (cp <= 0xFFFF) {
            bytes[0] = 0xE0 | (cp >> 12);
            bytes[1] = 0x80 | ((cp >> 6) & 0x3F);
            bytes[2] = 0x80 | (cp & 0x3F);
            length = 3;
        } else {
            bytes[0] = 0xF0 | (cp >> 18);
            bytes[1] = 0x80 | ((cp >> 12) & 0x3F);
            bytes[2] = 0x80 | ((cp >> 6) & 0x3F);
            bytes[3] = 0x80 | (cp & 0x3F);
            length = 4;
        }

        if (out + length >= outputSize) {
            break;
        }

        memcpy(output + out, bytes, length);
        out += length;
    }

    output[out] = '\0';
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Add Application form */

static void beginAddApplication(void) {
    memset(&draftApp, 0, sizeof(draftApp));
    memset(&originalApp, 0, sizeof(originalApp));
    editingApplication = 0;
    formSelected = 0;
    formMessage[0] = '\0';
    currentPage = PAGE_ADD_APPLICATION;
}

static void beginEditApplication(void) {
    const HomebrewApp *app = databaseGetApp(appSelected);
    if (app == NULL) {
        return;
    }

    originalApp = *app;
    draftApp = *app;
    editingApplication = 1;
    formSelected = 0;
    formMessage[0] = '\0';
    currentPage = PAGE_EDIT_APPLICATION;
}

static void editDraftField(void) {
    int result = -1;

    switch (formSelected) {
        case 0:
            result = readImeText(u"Application Name",
                                 draftApp.name, sizeof(draftApp.name));
            break;
        case 1:
            result = readImeText(u"Application Version",
                                 draftApp.version, sizeof(draftApp.version));
            break;
        case 2:
            result = readImeText(u"Developer",
                                 draftApp.developer, sizeof(draftApp.developer));
            break;
        case 3:
            result = readImeText(u"Category",
                                 draftApp.category, sizeof(draftApp.category));
            break;
        default:
            return;
    }

    if (result == 0) {
        formMessage[0] = '\0';
    }
}

static int saveDraftApplication(void) {
    if (draftApp.name[0] == '\0') {
        snprintf(formMessage, sizeof(formMessage),
                 "Application name is required.");
        return -1;
    }

    if (editingApplication) {
        draftApp.id = originalApp.id;

        if (databaseUpdateApp(originalApp.id, &draftApp) != 0) {
            snprintf(formMessage, sizeof(formMessage),
                     "Could not update application.");
            return -1;
        }

        if (databaseSave() != 0) {
            databaseUpdateApp(originalApp.id, &originalApp);
            databaseSave();
            snprintf(formMessage, sizeof(formMessage),
                     "Could not save changes. Please try again.");
            return -1;
        }

        formMessage[0] = '\0';
        return 0;
    }

    int newId = databaseAddApp(&draftApp);
    if (newId < 0) {
        snprintf(formMessage, sizeof(formMessage),
                 "Could not add application to database.");
        return -1;
    }

    if (databaseSave() != 0) {
        databaseDeleteApp(newId);
        databaseSave();
        snprintf(formMessage, sizeof(formMessage),
                 "Could not save database. Please try again.");
        return -1;
    }

    int count = getAppCount();
    if (count > 0) {
        appSelected = count - 1;
    }

    formMessage[0] = '\0';
    return 0;
}

/* Header and footer                                                         */
/* ------------------------------------------------------------------------- */

static void drawHeader(vita2d_pgf *font, const char *subtitle) {
    vita2d_draw_rectangle(
        0, 0, SCREEN_WIDTH, 105,
        COLOR_PANEL
    );

    drawText(
        font, 40, 49,
        COLOR_WHITE, 1.5f,
        "VitaCompanion"
    );

    drawText(
        font, 42, 76,
        COLOR_MUTED, 0.75f,
        subtitle
    );

    drawText(
        font, 825, 48,
        COLOR_ACCENT, 0.9f,
        "v1.0.0"
    );

    vita2d_draw_rectangle(
        0, 103, SCREEN_WIDTH, 2,
        COLOR_BORDER
    );
}

static void drawFooter(vita2d_pgf *font) {
    const char *actionHint = "O: Select";

    if (currentPage == PAGE_APP_DETAIL) {
        actionHint = "O: Edit   △: Delete";
    } else if (currentPage == PAGE_RECORDS) {
        actionHint = "O: View   △: Add";
    } else if (currentPage == PAGE_RECORD_DETAIL) {
        actionHint = "O: Edit   △: Delete";
    } else if (currentPage == PAGE_DELETE_RECORD_CONFIRM) {
        actionHint = "Left/Right: Choose   O: Confirm";
    }

    vita2d_draw_rectangle(0, 505, SCREEN_WIDTH, 39, COLOR_PANEL);

    drawText(font, 35, 530, COLOR_MUTED, 0.72f, "DPAD: Navigate");
    drawText(font, 300, 530, COLOR_WHITE, 0.72f, actionHint);
    drawText(font, 825, 530, COLOR_WHITE, 0.72f, "X: Back");
}

/* ------------------------------------------------------------------------- */
/* Pages                                                                     */
/* ------------------------------------------------------------------------- */

static void drawHome(vita2d_pgf *font) {
    drawHeader(font, "HOMEBREW COMPATIBILITY RECORDER");

    drawText(
        font, 45, 145,
        COLOR_MUTED, 0.85f,
        "MAIN MENU"
    );

    for (int i = 0; i < HOME_COUNT; i++) {
        int y = 150 + i * 82;
        unsigned int bg =
            (i == homeSelected) ? COLOR_SELECTED : COLOR_PANEL;

        vita2d_draw_rectangle(40, y, 880, 70, bg);

        if (i == homeSelected) {
            vita2d_draw_rectangle(40, y, 5, 70, COLOR_ACCENT);
        }

        drawText(
            font, 65, y + 36,
            COLOR_WHITE, 1.0f,
            homeMenu[i]
        );

        if (i == homeSelected) {
            drawText(font, 860, y + 47, COLOR_ACCENT, 1.0f, ">");
        }
    }

    drawFooter(font);
}

static void drawApplications(vita2d_pgf *font) {
    drawHeader(font, "APPLICATION LIBRARY");

    int count = getAppCount();

    drawText(
        font, 45, 145,
        COLOR_MUTED, 0.85f,
        "REGISTERED HOMEBREW APPLICATIONS"
    );

    char countText[64];
    snprintf(countText, sizeof(countText), "%d apps", count);
    drawText(font, 820, 145, COLOR_ACCENT, 0.8f, countText);

    if (count == 0) {
        drawText(
            font, 45, 220,
            COLOR_YELLOW, 0.9f,
            "No applications in the database yet."
        );
        drawText(
            font, 45, 255,
            COLOR_MUTED, 0.8f,
            "Add an application through the database functions."
        );
        drawFooter(font);
        return;
    }

    int first = 0;
    if (appSelected >= LIST_VISIBLE) {
        first = appSelected - LIST_VISIBLE + 1;
    }

    for (int visible = 0; visible < LIST_VISIBLE; visible++) {
        int index = first + visible;
        if (index >= count) {
            break;
        }

        const HomebrewApp *app = databaseGetApp(index);
        if (app == NULL) {
            continue;
        }

        int y = 170 + visible * 100;
        unsigned int bg =
            (index == appSelected) ? COLOR_SELECTED : COLOR_PANEL;

        vita2d_draw_rectangle(40, y, 880, 82, bg);

        if (index == appSelected) {
            vita2d_draw_rectangle(40, y, 5, 82, COLOR_ACCENT);
        }

        drawText(font, 65, y + 32, COLOR_WHITE, 1.0f, app->name);
        drawText(font, 65, y + 57, COLOR_MUTED, 0.75f, app->category);

        const char *status = getAppCompatibility(app->id);
        drawText(
            font, 745, y + 43,
            getStatusColor(status), 0.8f,
            status
        );
    }

    drawFooter(font);
}

static void drawAppDetail(vita2d_pgf *font) {
    int count = getAppCount();

    drawHeader(font, "APPLICATION DETAILS");

    if (count <= 0) {
        drawText(font, 45, 180, COLOR_YELLOW, 0.9f, "No application selected.");
        drawFooter(font);
        return;
    }

    const HomebrewApp *app = databaseGetApp(appSelected);
    if (app == NULL) {
        drawText(font, 45, 180, COLOR_RED, 0.9f, "Unable to read application.");
        drawFooter(font);
        return;
    }

    const char *compatibility = getAppCompatibility(app->id);

    drawText(font, 45, 150, COLOR_ACCENT, 1.2f, app->name);
    drawText(font, 45, 210, COLOR_WHITE, 0.9f, "Application Information");

    drawText(font, 65, 250, COLOR_MUTED, 0.85f, "Version:");
    drawText(font, 300, 250, COLOR_WHITE, 0.85f, app->version);

    drawText(font, 65, 290, COLOR_MUTED, 0.85f, "Developer:");
    drawText(font, 300, 290, COLOR_WHITE, 0.85f, app->developer);

    drawText(font, 65, 330, COLOR_MUTED, 0.85f, "Category:");
    drawText(font, 300, 330, COLOR_WHITE, 0.85f, app->category);

    drawText(font, 65, 370, COLOR_MUTED, 0.85f, "Compatibility:");
    drawText(
        font, 300, 370,
        getStatusColor(compatibility), 0.85f,
        compatibility
    );

    drawFooter(font);
}

static void drawDeleteConfirmation(vita2d_pgf *font) {
    drawHeader(font, "DELETE APPLICATION");

    const HomebrewApp *app = databaseGetApp(appSelected);
    if (app == NULL) {
        drawText(font, 45, 180, COLOR_RED, 0.9f,
                 "Unable to find selected application.");
        drawFooter(font);
        return;
    }

    drawText(font, 45, 165, COLOR_WHITE, 0.95f,
             "Are you sure you want to delete this application?");
    drawText(font, 65, 220, COLOR_YELLOW, 1.0f, app->name);
    drawText(font, 45, 275, COLOR_MUTED, 0.8f,
             "The app and its linked compatibility records will be removed.");

    unsigned int confirmBg = deleteConfirmSelected == 0 ?
                             COLOR_SELECTED : COLOR_PANEL;
    unsigned int cancelBg = deleteConfirmSelected == 1 ?
                            COLOR_SELECTED : COLOR_PANEL;

    vita2d_draw_rectangle(40, 350, 430, 55, confirmBg);
    vita2d_draw_rectangle(490, 350, 430, 55, cancelBg);

    if (deleteConfirmSelected == 0) {
        vita2d_draw_rectangle(40, 350, 5, 55, COLOR_RED);
    } else {
        vita2d_draw_rectangle(490, 350, 5, 55, COLOR_ACCENT);
    }

    drawText(font, 65, 382, COLOR_WHITE, 0.9f, "Confirm Delete");
    drawText(font, 515, 382, COLOR_WHITE, 0.9f, "Cancel");

    if (deleteMessage[0] != '\0') {
        drawText(font, 45, 435, COLOR_RED, 0.75f, deleteMessage);
    }

    drawFooter(font);
}

static void drawAddApplication(vita2d_pgf *font) {
    drawHeader(font, editingApplication ?
               "EDIT APPLICATION" : "ADD APPLICATION");

    drawText(font, 45, 145, COLOR_MUTED, 0.85f,
             editingApplication ?
             "EDIT APPLICATION INFORMATION" :
             "APPLICATION INFORMATION");

    const char *labels[4] = {
        "Name", "Version", "Developer", "Category"
    };
    const char *values[4] = {
        draftApp.name, draftApp.version,
        draftApp.developer, draftApp.category
    };

    for (int i = 0; i < 4; i++) {
        int y = 165 + i * 61;
        unsigned int bg = (i == formSelected) ?
                          COLOR_SELECTED : COLOR_PANEL;

        vita2d_draw_rectangle(40, y, 880, 50, bg);
        if (i == formSelected) {
            vita2d_draw_rectangle(40, y, 5, 50, COLOR_ACCENT);
        }

        drawText(font, 65, y + 20, COLOR_MUTED, 0.75f, labels[i]);

        const char *value = values[i][0] ? values[i] : "(Press O to enter)";
        drawText(font, 300, y + 31, COLOR_WHITE, 0.85f, value);
    }

    int buttonY = 420;
    unsigned int saveBg = (formSelected == 4) ?
                          COLOR_SELECTED : COLOR_PANEL;
    unsigned int cancelBg = (formSelected == 5) ?
                            COLOR_SELECTED : COLOR_PANEL;

    vita2d_draw_rectangle(40, buttonY, 430, 48, saveBg);
    vita2d_draw_rectangle(490, buttonY, 430, 48, cancelBg);

    if (formSelected == 4) {
        vita2d_draw_rectangle(40, buttonY, 5, 48, COLOR_GREEN);
    } else if (formSelected == 5) {
        vita2d_draw_rectangle(490, buttonY, 5, 48, COLOR_ACCENT);
    }

    drawText(font, 65, buttonY + 30,
             formSelected == 4 ? COLOR_GREEN : COLOR_WHITE,
             0.9f, editingApplication ? "Save Changes" : "Save Application");
    drawText(font, 515, buttonY + 30, COLOR_WHITE,
             0.9f, "Cancel");

    if (formMessage[0] != '\0') {
        drawText(font, 45, 490, COLOR_YELLOW, 0.75f, formMessage);
    } else {
        drawText(font, 45, 490, COLOR_MUTED, 0.7f,
                 "Name is required. Other fields are optional.");
    }

    drawFooter(font);
}

static void beginAddCompatibilityRecord(void) {
    if (getAppCount() <= 0) {
        snprintf(recordFormMessage, sizeof(recordFormMessage),
                 "Add an application first.");
        return;
    }

    memset(&draftRecord, 0, sizeof(draftRecord));
    memset(&originalRecord, 0, sizeof(originalRecord));
    editingCompatibilityRecord = 0;
    recordWasEdited = 0;
    recordAppIndex = appSelected;
    if (recordAppIndex >= getAppCount()) recordAppIndex = 0;
    recordStatusIndex = 3;
    snprintf(draftRecord.status, sizeof(draftRecord.status),
             "%s", recordStatuses[recordStatusIndex]);
    recordFormSelected = 0;
    recordFormMessage[0] = '\0';
    currentPage = PAGE_ADD_RECORD;
}

static void beginEditCompatibilityRecord(void) {
    const CompatibilityRecord *record = databaseGetRecord(recordSelected);
    if (record == NULL) {
        snprintf(recordFormMessage, sizeof(recordFormMessage),
                 "Selected record could not be found.");
        return;
    }

    draftRecord = *record;
    originalRecord = *record;
    editingCompatibilityRecord = 1;
    recordWasEdited = 0;
    recordAppIndex = 0;

    int appCount = getAppCount();
    for (int i = 0; i < appCount; i++) {
        const HomebrewApp *app = databaseGetApp(i);
        if (app != NULL && app->id == record->app_id) {
            recordAppIndex = i;
            break;
        }
    }

    recordStatusIndex = RECORD_STATUS_COUNT - 1;
    for (int i = 0; i < RECORD_STATUS_COUNT; i++) {
        if (strcmp(record->status, recordStatuses[i]) == 0) {
            recordStatusIndex = i;
            break;
        }
    }

    recordFormSelected = 1;
    recordFormMessage[0] = '\0';
    currentPage = PAGE_ADD_RECORD;
}

static void editCompatibilityRecordField(void) {
    int result = -1;
    if (recordFormSelected == 1) {
        result = readImeText(u"Firmware Version",
                             draftRecord.firmware,
                             sizeof(draftRecord.firmware));
    } else if (recordFormSelected == 3) {
        result = readImeText(u"Compatibility Notes",
                             draftRecord.notes,
                             sizeof(draftRecord.notes));
    }
    if (result == 0) recordFormMessage[0] = '\0';
}

static int saveCompatibilityRecord(void) {
    int appCount = getAppCount();
    if (appCount <= 0 || recordAppIndex < 0 ||
        recordAppIndex >= appCount) {
        snprintf(recordFormMessage, sizeof(recordFormMessage),
                 "Please select a valid application.");
        return -1;
    }

    const HomebrewApp *app = databaseGetApp(recordAppIndex);
    if (app == NULL) {
        snprintf(recordFormMessage, sizeof(recordFormMessage),
                 "Selected application was not found.");
        return -1;
    }

    draftRecord.app_id = app->id;
    snprintf(draftRecord.status, sizeof(draftRecord.status),
             "%s", recordStatuses[recordStatusIndex]);

    if (editingCompatibilityRecord) {
        int recordId = originalRecord.id;
        draftRecord.id = recordId;

        if (databaseUpdateRecord(recordId, &draftRecord) != 0) {
            snprintf(recordFormMessage, sizeof(recordFormMessage),
                     "Could not update compatibility record.");
            return -1;
        }

        if (databaseSave() != 0) {
            databaseUpdateRecord(recordId, &originalRecord);
            databaseSave();
            snprintf(recordFormMessage, sizeof(recordFormMessage),
                     "Save failed; original record restored.");
            return -1;
        }

        for (int i = 0; i < getRecordCount(); i++) {
            const CompatibilityRecord *record = databaseGetRecord(i);
            if (record != NULL && record->id == recordId) {
                recordSelected = i;
                break;
            }
        }

        editingCompatibilityRecord = 0;
        recordWasEdited = 1;
        recordFormMessage[0] = '\0';
        return 0;
    }

    int newId = databaseAddRecord(&draftRecord);
    if (newId < 0) {
        snprintf(recordFormMessage, sizeof(recordFormMessage),
                 "Could not add compatibility record.");
        return -1;
    }

    if (databaseSave() != 0) {
        databaseDeleteRecord(newId);
        databaseSave();
        snprintf(recordFormMessage, sizeof(recordFormMessage),
                 "Could not save database.");
        return -1;
    }

    int savedCount = getRecordCount();
    recordSelected = savedCount > 0 ? savedCount - 1 : 0;
    recordFormMessage[0] = '\0';
    return 0;
}

static void drawAddCompatibilityRecord(vita2d_pgf *font) {
    drawHeader(font, editingCompatibilityRecord ?
               "EDIT COMPATIBILITY RECORD" :
               "ADD COMPATIBILITY RECORD");
    drawText(font, 45, 145, COLOR_MUTED, 0.85f,
             "COMPATIBILITY TEST INFORMATION");

    const HomebrewApp *app = databaseGetApp(recordAppIndex);
    const char *appName = app ? app->name : "(No application)";
    const char *labels[4] = {
        "Application", "Firmware", "Status", "Notes"
    };
    const char *values[4] = {
        appName,
        draftRecord.firmware[0] ? draftRecord.firmware : "(Press O to enter)",
        recordStatuses[recordStatusIndex],
        draftRecord.notes[0] ? draftRecord.notes : "(Press O to enter)"
    };

    for (int i = 0; i < 4; i++) {
        int y = 165 + i * 61;
        unsigned int bg = (i == recordFormSelected) ?
                          COLOR_SELECTED : COLOR_PANEL;
        vita2d_draw_rectangle(40, y, 880, 50, bg);
        if (i == recordFormSelected)
            vita2d_draw_rectangle(40, y, 5, 50, COLOR_ACCENT);
        drawText(font, 65, y + 20, COLOR_MUTED, 0.75f, labels[i]);
        drawText(font, 300, y + 31, COLOR_WHITE, 0.82f, values[i]);
        if (i == 0 || i == 2)
            drawText(font, 860, y + 31, COLOR_ACCENT, 0.8f, "< >");
    }

    int by = 420;
    vita2d_draw_rectangle(40, by, 430, 48,
        recordFormSelected == 4 ? COLOR_SELECTED : COLOR_PANEL);
    vita2d_draw_rectangle(490, by, 430, 48,
        recordFormSelected == 5 ? COLOR_SELECTED : COLOR_PANEL);
    if (recordFormSelected == 4)
        vita2d_draw_rectangle(40, by, 5, 48, COLOR_GREEN);
    if (recordFormSelected == 5)
        vita2d_draw_rectangle(490, by, 5, 48, COLOR_ACCENT);
    drawText(font, 65, by + 30, COLOR_WHITE, 0.9f,
             editingCompatibilityRecord ? "Save Changes" : "Save Record");
    drawText(font, 515, by + 30, COLOR_WHITE, 0.9f, "Cancel");

    drawText(font, 45, 485, COLOR_YELLOW, 0.72f,
             recordFormMessage[0] ? recordFormMessage :
             "Left/Right: change Application or Status");
    drawFooter(font);
}

static void drawRecords(vita2d_pgf *font) {
    drawHeader(font, "COMPATIBILITY RECORDS");

    int count = getRecordCount();

    drawText(font, 45, 145, COLOR_MUTED, 0.85f, "COMPATIBILITY TEST HISTORY");

    char countText[64];
    snprintf(countText, sizeof(countText), "%d records", count);
    drawText(font, 820, 145, COLOR_ACCENT, 0.8f, countText);

    if (count == 0) {
        drawText(
            font, 45, 220,
            COLOR_YELLOW, 0.9f,
            "No compatibility records in the database yet."
        );
        drawText(font, 45, 270, COLOR_MUTED, 0.8f,
                 "Press Triangle to add a record.");
        drawFooter(font);
        return;
    }

    int first = 0;
    if (recordSelected >= LIST_VISIBLE) {
        first = recordSelected - LIST_VISIBLE + 1;
    }

    for (int visible = 0; visible < LIST_VISIBLE; visible++) {
        int index = first + visible;
        if (index >= count) {
            break;
        }

        const CompatibilityRecord *record =
            databaseGetRecord(index);

        if (record == NULL) {
            continue;
        }

        int y = 170 + visible * 100;
        unsigned int bg =
            (index == recordSelected) ? COLOR_SELECTED : COLOR_PANEL;

        vita2d_draw_rectangle(40, y, 880, 82, bg);

        if (index == recordSelected) {
            vita2d_draw_rectangle(40, y, 5, 82, COLOR_ACCENT);
        }

        char appName[DB_TEXT_SIZE];
        snprintf(appName, sizeof(appName), "%s", getApplicationNameById(record->app_id));

        drawText(font, 65, y + 30, COLOR_WHITE, 0.9f, appName);
        drawText(font, 65, y + 57, COLOR_MUTED, 0.75f, record->firmware);

        drawText(
            font, 745, y + 43,
            getStatusColor(record->status), 0.8f,
            record->status
        );
    }

    drawFooter(font);
}


static const char *getApplicationNameById(int appId) {
    int count = getAppCount();

    for (int i = 0; i < count; i++) {
        const HomebrewApp *app = databaseGetApp(i);
        if (app != NULL && app->id == appId) {
            return app->name;
        }
    }

    return "Unknown Application";
}

static void drawRecordDetail(vita2d_pgf *font) {
    drawHeader(font, "COMPATIBILITY RECORD DETAILS");

    const CompatibilityRecord *record =
        databaseGetRecord(recordSelected);

    if (record == NULL) {
        drawText(font, 45, 190, COLOR_YELLOW, 0.9f,
                 "This compatibility record is unavailable.");
        drawText(font, 45, 235, COLOR_MUTED, 0.8f,
                 "Press X to return to the records list.");
        drawFooter(font);
        return;
    }

    drawText(font, 45, 145, COLOR_MUTED, 0.82f, "APPLICATION");
    drawText(font, 45, 183, COLOR_WHITE, 1.0f,
             getApplicationNameById(record->app_id));

    char idText[64];
    snprintf(idText, sizeof(idText), "Record ID: %d", record->id);
    drawText(font, 700, 183, COLOR_MUTED, 0.72f, idText);

    drawText(font, 45, 235, COLOR_MUTED, 0.82f, "FIRMWARE");
    drawText(font, 45, 270, COLOR_WHITE, 0.9f,
             record->firmware[0] ? record->firmware : "Not specified");

    drawText(font, 490, 235, COLOR_MUTED, 0.82f, "COMPATIBILITY");
    drawText(font, 490, 270, getStatusColor(record->status), 0.9f,
             record->status[0] ? record->status : "Unknown");

    drawText(font, 45, 325, COLOR_MUTED, 0.82f, "NOTES");

    if (record->notes[0] == '\0') {
        drawText(font, 45, 365, COLOR_MUTED, 0.82f,
                 "No notes were added to this record.");
    } else {
        /* Display notes in short lines to fit the Vita screen. */
        const char *notes = record->notes;
        int y = 365;
        char line[96];
        while (*notes != '\0' && y <= 440) {
            size_t n = 0;
            while (notes[n] != '\0' && notes[n] != '\n' &&
                   n < sizeof(line) - 1) {
                line[n] = notes[n];
                n++;
            }
            line[n] = '\0';
            drawText(font, 45, (float)y, COLOR_WHITE, 0.78f, line);
            notes += n;
            if (*notes == '\n') notes++;
            y += 25;
        }
        if (*notes != '\0') {
            drawText(font, 45, 465, COLOR_YELLOW, 0.7f,
                     "Notes truncated on screen.");
        }
    }

    drawFooter(font);
}

static void drawSettings(vita2d_pgf *font) {
    drawHeader(font, "ABOUT VITACOMPANION");

    drawText(font, 45, 165, COLOR_WHITE, 1.0f, "VitaCompanion Information:");
    drawText(font, 45, 220, COLOR_MUTED, 0.85f, "Application Version: 1.0.0");
    drawText(font, 45, 260, COLOR_MUTED, 0.85f, "Database: JSON (local storage)");
    drawText(font, 45, 300, COLOR_MUTED, 0.85f, "Created by: Made 'MuppetNoob' Daliant");

    drawFooter(font);
}

static void drawDatabaseError(vita2d_pgf *font) {
    drawHeader(font, "DATABASE ERROR");

    drawText(
        font, 45, 180,
        COLOR_RED, 0.95f,
        "Database initialization failed."
    );

    drawText(
        font, 45, 225,
        COLOR_MUTED, 0.8f,
        "Check database.c and the Vita storage path."
    );

    drawText(
        font, 45, 270,
        COLOR_MUTED, 0.8f,
        "Press X to return to the home screen."
    );

    drawFooter(font);
}

/* ------------------------------------------------------------------------- */
/* Rendering                                                                 */
/* ------------------------------------------------------------------------- */

static void drawDeleteRecordConfirmation(vita2d_pgf *font);

static void drawScreen(vita2d_pgf *font) {
    vita2d_start_drawing();
    vita2d_clear_screen();

    switch (currentPage) {
        case PAGE_HOME:
            drawHome(font);
            break;
        case PAGE_APPLICATIONS:
            drawApplications(font);
            break;
        case PAGE_APP_DETAIL:
            drawAppDetail(font);
            break;
        case PAGE_RECORDS:
            drawRecords(font);
            break;
        case PAGE_RECORD_DETAIL:
            drawRecordDetail(font);
            break;
        case PAGE_SETTINGS:
            drawSettings(font);
            break;
        case PAGE_ADD_APPLICATION:
        case PAGE_EDIT_APPLICATION:
            drawAddApplication(font);
            break;
        case PAGE_DELETE_CONFIRM:
            drawDeleteConfirmation(font);
            break;
        case PAGE_DELETE_RECORD_CONFIRM:
            drawDeleteRecordConfirmation(font);
            break;
        case PAGE_ADD_RECORD:
            drawAddCompatibilityRecord(font);
            break;
        case PAGE_DATABASE_ERROR:
            drawDatabaseError(font);
            break;
    }

    vita2d_end_drawing();
    vita2d_swap_buffers();
}

/* Confirmation screen for deleting one compatibility record. */
static void drawDeleteRecordConfirmation(vita2d_pgf *font) {
    drawHeader(font, "DELETE COMPATIBILITY RECORD");
    const CompatibilityRecord *record = databaseGetRecord(recordSelected);

    if (record == NULL) {
        drawText(font, 45, 180, COLOR_RED, 0.9f,
                 "Selected record could not be found.");
        drawFooter(font);
        return;
    }

    drawText(font, 45, 160, COLOR_WHITE, 0.9f,
             "Delete this compatibility record?");
    drawText(font, 65, 215, COLOR_YELLOW, 0.9f,
             getApplicationNameById(record->app_id));

    char firmwareLine[96];
    snprintf(firmwareLine, sizeof(firmwareLine),
             "Firmware: %.60s", record->firmware);
    drawText(font, 65, 255, COLOR_MUTED, 0.8f, firmwareLine);
    drawText(font, 45, 300, COLOR_MUTED, 0.8f,
             "This removes only this record, not the application.");

    unsigned int yesBg = recordDeleteConfirmSelected == 0 ?
                         COLOR_SELECTED : COLOR_PANEL;
    unsigned int noBg = recordDeleteConfirmSelected == 1 ?
                        COLOR_SELECTED : COLOR_PANEL;
    vita2d_draw_rectangle(40, 360, 430, 55, yesBg);
    vita2d_draw_rectangle(490, 360, 430, 55, noBg);

    if (recordDeleteConfirmSelected == 0) {
        vita2d_draw_rectangle(40, 360, 5, 55, COLOR_RED);
    } else {
        vita2d_draw_rectangle(490, 360, 5, 55, COLOR_ACCENT);
    }

    drawText(font, 65, 392, COLOR_WHITE, 0.9f, "Confirm Delete");
    drawText(font, 515, 392, COLOR_WHITE, 0.9f, "Cancel");
    if (recordDeleteMessage[0])
        drawText(font, 45, 450, COLOR_RED, 0.75f,
                 recordDeleteMessage);
    drawFooter(font);
}

static void deleteSelectedCompatibilityRecord(void) {
    const CompatibilityRecord *record = databaseGetRecord(recordSelected);
    if (record == NULL) {
        snprintf(recordDeleteMessage, sizeof(recordDeleteMessage),
                 "Selected record could not be found.");
        return;
    }

    CompatibilityRecord backup = *record;
    int recordId = backup.id;

    if (databaseDeleteRecord(recordId) != 0) {
        snprintf(recordDeleteMessage, sizeof(recordDeleteMessage),
                 "Could not delete compatibility record.");
        return;
    }

    if (databaseSave() != 0) {
        /* Restore the record in memory if persistence failed. */
        databaseAddRecord(&backup);
        databaseSave();
        snprintf(recordDeleteMessage, sizeof(recordDeleteMessage),
                 "Save failed; record restored if possible.");
        return;
    }

    int count = getRecordCount();
    if (count <= 0) {
        recordSelected = 0;
        currentPage = PAGE_RECORDS;
    } else {
        if (recordSelected >= count) recordSelected = count - 1;
        currentPage = PAGE_RECORDS;
    }
    recordDeleteMessage[0] = '\0';
}

/* Delete the selected application and persist the database. */
static void deleteSelectedApplication(void) {
    const HomebrewApp *app = databaseGetApp(appSelected);
    if (app == NULL) {
        snprintf(deleteMessage, sizeof(deleteMessage),
                 "Selected application could not be found.");
        return;
    }

    int appId = app->id;

    /* Remove compatibility records linked to this application first. */
    int recordCount = getRecordCount();
    for (int i = recordCount - 1; i >= 0; i--) {
        const CompatibilityRecord *record = databaseGetRecord(i);
        if (record != NULL && record->app_id == appId) {
            int recordId = record->id;
            if (databaseDeleteRecord(recordId) != 0) {
                snprintf(deleteMessage, sizeof(deleteMessage),
                         "Could not remove linked compatibility records.");
                return;
            }
        }
    }

    if (databaseDeleteApp(appId) != 0) {
        snprintf(deleteMessage, sizeof(deleteMessage),
                 "Could not delete application.");
        return;
    }

    if (databaseSave() != 0) {
        snprintf(deleteMessage, sizeof(deleteMessage),
                 "Deleted in memory, but save failed.");
        currentPage = PAGE_APPLICATIONS;
        return;
    }

    int remaining = getAppCount();
    if (remaining <= 0) {
        appSelected = 0;
    } else if (appSelected >= remaining) {
        appSelected = remaining - 1;
    }

    deleteMessage[0] = '\0';
    currentPage = PAGE_APPLICATIONS;
}

/* ------------------------------------------------------------------------- */
/* Controller input                                                          */
/* ------------------------------------------------------------------------- */

static void handleInput(unsigned int pressed) {
    clampSelections();

    if (currentPage == PAGE_HOME) {
        if (pressed & SCE_CTRL_UP) {
            homeSelected = (homeSelected + HOME_COUNT - 1) % HOME_COUNT;
        }

        if (pressed & SCE_CTRL_DOWN) {
            homeSelected = (homeSelected + 1) % HOME_COUNT;
        }

        if (pressed & SCE_CTRL_CIRCLE) {
            switch (homeSelected) {
                case 0:
                    currentPage = PAGE_APPLICATIONS;
                    break;

                case 1:
                    beginAddApplication();
                    break;

                case 2:
                    currentPage = PAGE_RECORDS;
                    break;

                case 3:
                    currentPage = PAGE_SETTINGS;
                    break;
            }
        }
    } else if (currentPage == PAGE_APPLICATIONS) {
        int count = getAppCount();

        if (count > 0 && (pressed & SCE_CTRL_UP)) {
            appSelected = (appSelected + count - 1) % count;
        }

        if (count > 0 && (pressed & SCE_CTRL_DOWN)) {
            appSelected = (appSelected + 1) % count;
        }

        if (pressed & SCE_CTRL_CIRCLE) {
            if (count > 0) {
                currentPage = PAGE_APP_DETAIL;
            }
        }

        if (pressed & SCE_CTRL_CROSS) {
            currentPage = PAGE_HOME;
        }
    } else if (currentPage == PAGE_APP_DETAIL) {
        if (pressed & SCE_CTRL_CIRCLE) {
            beginEditApplication();
        }
        if (pressed & SCE_CTRL_TRIANGLE) {
            deleteConfirmSelected = 1; /* Start on Cancel for safety. */
            deleteMessage[0] = '\0';
            currentPage = PAGE_DELETE_CONFIRM;
        }
        if (pressed & SCE_CTRL_CROSS) {
            currentPage = PAGE_APPLICATIONS;
        }
    } else if (currentPage == PAGE_DELETE_CONFIRM) {
        if (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_UP | SCE_CTRL_DOWN)) {
            deleteConfirmSelected = 1 - deleteConfirmSelected;
        }

        if (pressed & SCE_CTRL_CIRCLE) {
            if (deleteConfirmSelected == 0) {
                deleteSelectedApplication();
            } else {
                deleteMessage[0] = '\0';
                currentPage = PAGE_APP_DETAIL;
            }
        }

        if (pressed & SCE_CTRL_CROSS) {
            deleteMessage[0] = '\0';
            currentPage = PAGE_APP_DETAIL;
        }
    } else if (currentPage == PAGE_ADD_APPLICATION ||
               currentPage == PAGE_EDIT_APPLICATION) {
        if (pressed & SCE_CTRL_UP) {
            formSelected = (formSelected + FORM_ITEM_COUNT - 1) %
                          FORM_ITEM_COUNT;
        }

        if (pressed & SCE_CTRL_DOWN) {
            formSelected = (formSelected + 1) % FORM_ITEM_COUNT;
        }

        if (pressed & SCE_CTRL_CIRCLE) {
            if (formSelected <= 3) {
                editDraftField();
            } else if (formSelected == 4) {
                if (saveDraftApplication() == 0) {
                    currentPage = editingApplication ?
                                 PAGE_APP_DETAIL : PAGE_APPLICATIONS;
                }
            } else {
                currentPage = editingApplication ?
                                 PAGE_APP_DETAIL : PAGE_HOME;
            }
        }

        if (pressed & SCE_CTRL_CROSS) {
            currentPage = editingApplication ?
                             PAGE_APP_DETAIL : PAGE_HOME;
        }
    } else if (currentPage == PAGE_ADD_RECORD) {
        if (pressed & SCE_CTRL_UP) {
            recordFormSelected = (recordFormSelected +
                RECORD_FORM_ITEM_COUNT - 1) % RECORD_FORM_ITEM_COUNT;
        }
        if (pressed & SCE_CTRL_DOWN) {
            recordFormSelected = (recordFormSelected + 1) %
                                 RECORD_FORM_ITEM_COUNT;
        }
        if (recordFormSelected == 0 &&
            (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT))) {
            int count = getAppCount();
            if (count > 0) {
                if (pressed & SCE_CTRL_LEFT)
                    recordAppIndex = (recordAppIndex + count - 1) % count;
                else
                    recordAppIndex = (recordAppIndex + 1) % count;
            }
        } else if (recordFormSelected == 2 &&
                   (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT))) {
            if (pressed & SCE_CTRL_LEFT)
                recordStatusIndex = (recordStatusIndex +
                    RECORD_STATUS_COUNT - 1) % RECORD_STATUS_COUNT;
            else
                recordStatusIndex = (recordStatusIndex + 1) %
                                    RECORD_STATUS_COUNT;
        }
        if (pressed & SCE_CTRL_CIRCLE) {
            if (recordFormSelected == 1 || recordFormSelected == 3) {
                editCompatibilityRecordField();
            } else if (recordFormSelected == 4) {
                if (saveCompatibilityRecord() == 0) {
                    currentPage = recordWasEdited ?
                                 PAGE_RECORD_DETAIL : PAGE_RECORDS;
                    recordWasEdited = 0;
                }
            } else if (recordFormSelected == 5) {
                recordFormMessage[0] = '\0';
                currentPage = editingCompatibilityRecord ?
                             PAGE_RECORD_DETAIL : PAGE_RECORDS;
                editingCompatibilityRecord = 0;
            }
        }
        if (pressed & SCE_CTRL_CROSS) {
            recordFormMessage[0] = '\0';
            currentPage = editingCompatibilityRecord ?
                         PAGE_RECORD_DETAIL : PAGE_RECORDS;
            editingCompatibilityRecord = 0;
        }
    } else if (currentPage == PAGE_RECORDS) {
        int count = getRecordCount();

        if (count > 0 && (pressed & SCE_CTRL_UP)) {
            recordSelected = (recordSelected + count - 1) % count;
        }

        if (count > 0 && (pressed & SCE_CTRL_DOWN)) {
            recordSelected = (recordSelected + 1) % count;
        }

        if (count > 0 && (pressed & SCE_CTRL_CIRCLE)) {
            currentPage = PAGE_RECORD_DETAIL;
        }

        if (pressed & SCE_CTRL_TRIANGLE) {
            beginAddCompatibilityRecord();
        }

        if (pressed & SCE_CTRL_CROSS) {
            currentPage = PAGE_HOME;
        }
    } else if (currentPage == PAGE_RECORD_DETAIL) {
        if (pressed & SCE_CTRL_CIRCLE) {
            beginEditCompatibilityRecord();
        }
        if (pressed & SCE_CTRL_TRIANGLE) {
            recordDeleteConfirmSelected = 1; /* Cancel first */
            recordDeleteMessage[0] = '\0';
            currentPage = PAGE_DELETE_RECORD_CONFIRM;
        }
        if (pressed & SCE_CTRL_CROSS) {
            currentPage = PAGE_RECORDS;
        }
    } else if (currentPage == PAGE_DELETE_RECORD_CONFIRM) {
        if (pressed & SCE_CTRL_LEFT) recordDeleteConfirmSelected = 0;
        if (pressed & SCE_CTRL_RIGHT) recordDeleteConfirmSelected = 1;
        if (pressed & SCE_CTRL_UP) recordDeleteConfirmSelected = 0;
        if (pressed & SCE_CTRL_DOWN) recordDeleteConfirmSelected = 1;
        if (pressed & SCE_CTRL_CIRCLE) {
            if (recordDeleteConfirmSelected == 0)
                deleteSelectedCompatibilityRecord();
            else
                currentPage = PAGE_RECORD_DETAIL;
        }
        if (pressed & SCE_CTRL_CROSS) {
            currentPage = PAGE_RECORD_DETAIL;
        }
    } else {
        if (pressed & SCE_CTRL_CROSS) {
            if (currentPage == PAGE_APP_DETAIL) {
                currentPage = PAGE_APPLICATIONS;
            } else {
                currentPage = PAGE_HOME;
            }
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Initial data if database is empty                                                                      */
/* ------------------------------------------------------------------------- */

static int seedDatabaseIfEmpty(void) {
    int count = databaseGetAppCount();

    /* Jika jumlah aplikasi tidak dapat dibaca */
    if (count < 0) {
        return -1;
    }

    /* Database sudah berisi data, jangan tambahkan lagi */
    if (count > 0) {
        return 0;
    }

    HomebrewApp apps[3];
    memset(apps, 0, sizeof(apps));

    /* Aplikasi 1: VitaDB Downloader */
    snprintf(
        apps[0].name,
        sizeof(apps[0].name),
        "VitaDB Downloader"
    );

    snprintf(
        apps[0].version,
        sizeof(apps[0].version),
        "Unknown"
    );

    snprintf(
        apps[0].developer,
        sizeof(apps[0].developer),
        "Rinnegatamante"
    );

    snprintf(
        apps[0].category,
        sizeof(apps[0].category),
        "Homebrew Manager"
    );

    /* Aplikasi 2: VitaShell */
    snprintf(
        apps[1].name,
        sizeof(apps[1].name),
        "VitaShell"
    );

    snprintf(
        apps[1].version,
        sizeof(apps[1].version),
        "Unknown"
    );

    snprintf(
        apps[1].developer,
        sizeof(apps[1].developer),
        "TheFloW"
    );

    snprintf(
        apps[1].category,
        sizeof(apps[1].category),
        "File Manager"
    );

    /* Aplikasi 3: Adrenaline */
    snprintf(
        apps[2].name,
        sizeof(apps[2].name),
        "Adrenaline"
    );

    snprintf(
        apps[2].version,
        sizeof(apps[2].version),
        "Unknown"
    );

    snprintf(
        apps[2].developer,
        sizeof(apps[2].developer),
        "TheFloW"
    );

    snprintf(
        apps[2].category,
        sizeof(apps[2].category),
        "PSP Environment"
    );

    /* Masukkan aplikasi ke database */
    for (int i = 0; i < 3; i++) {
        if (databaseAddApp(&apps[i]) < 0) {
            return -1;
        }
    }

    /* Simpan data ke file JSON */
    return databaseSave();
}


/* ------------------------------------------------------------------------- */
/* Main                                                                      */
/* ------------------------------------------------------------------------- */

int main(void) {
    SceCtrlData pad;
    unsigned int previousButtons = 0;

    sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
    SceAppUtilInitParam appUtilInit = {0};
    SceAppUtilBootParam appUtilBoot = {0};

    sceAppUtilInit(&appUtilInit, &appUtilBoot);

    SceCommonDialogConfigParam dialogConfig = {0};
    sceCommonDialogSetConfigParam(&dialogConfig);

    sceSysmoduleLoadModule(SCE_SYSMODULE_IME);

    if (vita2d_init() < 0) {
        sceKernelExitProcess(1);
        return 1;
    }

    vita2d_set_clear_color(COLOR_BG);

    vita2d_pgf *font = vita2d_load_default_pgf();
    if (font == NULL) {
        vita2d_fini();
        sceKernelExitProcess(1);
        return 1;
    }

    memset(&pad, 0, sizeof(pad));

    /* databaseInit() is expected to return 0 when initialization succeeds. */
    if (databaseInit() == 0 &&
        seedDatabaseIfEmpty() == 0) {

        databaseReady = 1;
        currentPage = PAGE_HOME;

    } else {

        databaseReady = 0;
        currentPage = PAGE_DATABASE_ERROR;
    }

    while (1) {
        sceCtrlPeekBufferPositive(0, &pad, 1);

        unsigned int pressed = pad.buttons & ~previousButtons;

        if (databaseReady) {
            handleInput(pressed);
        } else if (pressed & SCE_CTRL_CROSS) {
            currentPage = PAGE_HOME;
        }

        previousButtons = pad.buttons;

        drawScreen(font);

        sceKernelDelayThread(16667);
    }

    /* The PS Vita system handles the PS button; START is not an exit shortcut. */
    vita2d_wait_rendering_done();
    vita2d_free_pgf(font);
    vita2d_fini();

    sceKernelExitProcess(0);
    return 0;
}
