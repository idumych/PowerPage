/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_CONSTANTS_H
#define POWERPAGE_CONSTANTS_H

#include <SupportDefs.h>


extern const char* kAppSignature;
extern const char* kAppName;

// The journal file types: freedesktop's names (from Xournal++'s MIME
// package; Haiku has none of its own)
extern const char* kXoppType;
extern const char* kXojType;


enum {
	// File
	kMsgNew					= 'New ',
	kMsgNewAtStart			= 'NwSt',	// a blank journal if none is open
	kMsgOpenPanel			= 'OpPn',
	kMsgAnnotatePdf			= 'AnPd',	// an open panel for a PDF
	kMsgOpen				= 'Open',	// "refs"
	kMsgCloseTab			= 'ClTb',	// optional "tab" (not "index": menu items add their own)
	kMsgSave				= 'Save',
	kMsgSaveAs				= 'SvAs',
	kMsgSavePanelDone		= 'SvPD',
	kMsgExportPdf			= 'ExPf',
	kMsgExportPanelDone		= 'ExPD',
	kMsgPrint				= 'Prnt',
	kMsgImagesPanelDone		= 'ImPD',

	// Edit
	kMsgUndo				= 'Undo',
	kMsgRedo				= 'Redo',
	kMsgDelete				= 'Dele',
	kMsgFind				= 'Find',
	kMsgFindNext			= 'FnNx',
	kMsgFindPrevious		= 'FnPv',
	kMsgFindClose			= 'FnCl',
	kMsgFindTextChanged		= 'FnTx',
	kMsgSearchDone			= 'SrDn',

	// View
	kMsgFullscreen			= 'FlSc',
	kMsgShowToolbars		= 'ShTb',
	kMsgToggleSidebar		= 'TgSP',
	kMsgZoomIn				= 'ZmIn',
	kMsgZoomOut				= 'ZmOt',
	kMsgZoomSet				= 'ZmSt',	// "mode" int32, "zoom" float
	kMsgZoomSlider			= 'ZmSl',	// the status bar's slider moved

	// Navigation
	kMsgFirstPage			= 'PgFs',
	kMsgPreviousPage		= 'PgPv',
	kMsgNextPage			= 'PgNx',
	kMsgLastPage			= 'PgLs',
	kMsgGoToPage			= 'PgGo',	// "page" int32 (0-based); without
										// it, focuses the page field
	kMsgPageTyped			= 'PgTy',
	kMsgPreviousLayer		= 'LyPv',
	kMsgNextLayer			= 'LyNx',
	kMsgTopLayer			= 'LyTp',
	kMsgNextAnnotated		= 'AnNx',
	kMsgPreviousAnnotated	= 'AnPv',

	// Journal: pages
	kMsgNewPageBefore		= 'NpBf',
	kMsgNewPageAfter		= 'NpAf',
	kMsgNewPageAtEnd		= 'NpEn',
	kMsgDuplicatePage		= 'DpPg',
	kMsgDeletePage			= 'DlPg',
	kMsgMovePage			= 'MvPg',	// "from", "to"
	kMsgMovePageUp			= 'MvUp',
	kMsgMovePageDown		= 'MvDn',
	kMsgAppendPdfPages		= 'ApPd',
	kMsgInsertImages		= 'InIm',
	kMsgPaperFormat			= 'PpFm',	// opens the dialog
	kMsgPaperFormatChosen	= 'PpFC',	// "width", "height" float (points)
	kMsgPaperColor			= 'PpCl',	// opens the dialog
	kMsgPaperColorChosen	= 'PpCC',	// "color" uint32 (0xAARRGGBB)
	kMsgPaperStyle			= 'PpSt',	// "style" int32, "config" string
	kMsgPaperToAllPages		= 'PpAl',

	// Journal: layers (of the current page)
	kMsgAddLayerAbove		= 'LyAb',
	kMsgAddLayerBelow		= 'LyBl',
	kMsgDeleteLayer			= 'LyDl',
	kMsgMergeLayerDown		= 'LyMg',
	kMsgRenameLayer			= 'LyRn',	// opens the dialog
	kMsgLayerRenamed		= 'LyRd',	// "text"
	kMsgSelectLayer			= 'LySl',	// "layer" int32
	kMsgLayerVisibility		= 'LyVs',	// "layer" int32, "visible" bool

	// Journal: PowerPage's rotation, straightening and text recognition
	kMsgRotatePages			= 'RtPg',	// opens the dialog
	kMsgRotateCurrentCW		= 'RcCW',
	kMsgRotateCurrentCCW	= 'RcCC',
	kMsgAutoStraighten		= 'AuSt',	// opens the dialog
	kMsgAutoRotate			= 'AuRt',
	kMsgStraightenPage		= 'StPg',
	kMsgOcrPages			= 'OcrP',	// opens the dialog

	// Tools
	kMsgSetTool				= 'Tool',	// "tool" int32 (journal_tool)
	kMsgDefaultTool			= 'TlDf',
	kMsgSetAssist			= 'Asst',	// "assist" int32 (drawing_assist)
	kMsgSetWidth			= 'Wdth',	// "level" int32 (width_level)
	kMsgSetLineStyle		= 'LnSt',	// "style" int32 (pp::LineStyle)
	kMsgToggleFill			= 'Fill',
	kMsgFillOpacity			= 'FlOp',	// opens the dialog
	kMsgFillOpacityChosen	= 'FlOC',	// "alpha" int32
	kMsgEraserMode			= 'ErMd',	// "mode" int32 (eraser_mode)
	kMsgSetColor			= 'Colr',	// "color" uint32 (0xAARRGGBB)
	kMsgCustomColor			= 'CuCl',	// opens the dialog
	kMsgCustomColorChosen	= 'CuCC',	// "color" uint32
	kMsgTextFont			= 'Font',	// opens the dialog
	kMsgFontChosen			= 'FnCh',	// "family" string, "size" float

	// Dialog results and jobs
	kMsgRunRotate			= 'RnRt',
	kMsgRunStraighten		= 'RnSt',
	kMsgRunOcr				= 'RnOc',
	kMsgStraightenApply		= 'StAp',
	kMsgStraightenCancel	= 'StCn',
	kMsgStraightenAngle		= 'StAn',	// "page" int32, "angle" float
	kMsgJobDone				= 'JbDn',
	kMsgJobCancel			= 'JbCn',

	// Notifications
	kMsgDocumentChanged		= 'DcCh',	// document -> window, "source"
	kMsgPageRendered		= 'PgRn',	// Renderer -> its request's target
	kMsgTabSelected			= 'TbSl',	// "tab"
	kMsgStatusText			= 'StTx',	// "text"
	// document -> window: open "journal" (pp::Journal*, the window takes
	// it) in a new tab named "title", "text" in the status bar
	kMsgOpenJournal			= 'OpJn',
};


// Thickness steps, as in Xournal++'s tool options
enum width_level {
	kWidthVeryFine = 0,
	kWidthFine,
	kWidthMedium,
	kWidthThick,
	kWidthVeryThick,
	kWidthLevels
};


// Sidebar tabs
enum {
	kPanePages = 0,
	kPaneOutline,
	kPaneLayers
};


#endif	// POWERPAGE_CONSTANTS_H
