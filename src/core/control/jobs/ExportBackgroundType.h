/*
 * Xournal++
 *
 * Types of background export
 *
 * xournal-qt: upstream moved ExportBackgroundType out of the GTK header BaseExportJob.h into ExportParameters.h
 * (2026-10); this header only forwards to it for the fork's files that still name it (ImageExport,
 * XojCairoPdfExport, the CLI). See qt/docs/decisions/0002-upstream-seams.md.
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include "control/jobs/ExportParameters.h"  // for ExportBackgroundType
