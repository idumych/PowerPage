/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_CONSTANTS_H
#define POWERPAGE_CONSTANTS_H

#include <SupportDefs.h>


extern const char* kAppSignature;
extern const char* kAppName;


enum {
	// File
	kMsgNewFromImages		= 'NwIm',
	kMsgOpenPanel			= 'OpPn',
	kMsgOpen				= 'Open',	// "refs"
	kMsgCloseTab			= 'ClTb',	// optional "index"
	kMsgSave				= 'Save',
	kMsgSaveAs				= 'SvAs',
	kMsgSavePanelDone		= 'SvPD',
	kMsgImagesPanelDone		= 'ImPD',

	// Edit
	kMsgFind				= 'Find',
	kMsgFindNext			= 'FnNx',
	kMsgFindPrevious		= 'FnPv',
	kMsgFindClose			= 'FnCl',
	kMsgFindTextChanged		= 'FnTx',
	kMsgSearchDone			= 'SrDn',

	// View
	kMsgZoomIn				= 'ZmIn',
	kMsgZoomOut				= 'ZmOt',
	kMsgZoomSet				= 'ZmSt',	// "mode" int32, "zoom" float
	kMsgZoomTyped			= 'ZmTy',
	kMsgRotateViewCW		= 'RvCW',
	kMsgRotateViewCCW		= 'RvCC',
	kMsgToggleSidePane		= 'TgSP',
	kMsgShowPane			= 'ShPn',	// "pane" int32
	kMsgFirstPage			= 'PgFs',
	kMsgPreviousPage		= 'PgPv',
	kMsgNextPage			= 'PgNx',
	kMsgLastPage			= 'PgLs',
	kMsgGoToPage			= 'PgGo',	// "page" int32 (0-based)
	kMsgPageTyped			= 'PgTy',

	// Tools
	kMsgToolHand			= 'TlHd',
	kMsgToolSelectText		= 'TlSl',
	kMsgToolStraighten		= 'TlSt',

	// Document
	kMsgRotatePages			= 'RtPg',	// opens the dialog
	kMsgRotateCurrentCW		= 'RcCW',
	kMsgRotateCurrentCCW	= 'RcCC',
	kMsgAutoStraighten		= 'AuSt',	// opens the dialog
	kMsgAutoRotate			= 'AuRt',
	kMsgOcrPages			= 'OcrP',	// opens the dialog
	kMsgInsertImages		= 'InIm',
	kMsgDeletePage			= 'DlPg',
	kMsgMovePage			= 'MvPg',	// "from", "to"

	// Dialog results and jobs
	kMsgRunRotate			= 'RnRt',
	kMsgRunStraighten		= 'RnSt',
	kMsgRunOcr				= 'RnOc',
	kMsgStraightenApply		= 'StAp',
	kMsgStraightenCancel	= 'StCn',
	kMsgStraightenAngle		= 'StAn',	// "angle" float
	kMsgJobDone				= 'JbDn',
	kMsgJobCancel			= 'JbCn',

	// View <-> window notifications
	kMsgPageChanged			= 'PgCh',	// "page", "count"
	kMsgZoomChanged			= 'ZmCh',	// "zoom" float, "mode" int32
	kMsgDocumentChanged		= 'DcCh',
	kMsgSelectionChanged	= 'SlCh',
	kMsgPageRendered		= 'PgRn',
	kMsgTabSelected			= 'TbSl',	// "index"
	kMsgStatusText			= 'StTx',	// "text"
};


// Zoom modes
enum zoom_mode {
	kZoomCustom = 0,
	kZoomFitPage,
	kZoomFitWidth,
	kZoomActualSize
};


// Tools
enum page_tool {
	kToolHand = 0,
	kToolSelectText,
	kToolStraighten
};


// Side pane tabs
enum {
	kPaneThumbnails = 0,
	kPaneBookmarks,
	kPaneText
};


#endif	// POWERPAGE_CONSTANTS_H
