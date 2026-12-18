/**
 * @file fsposeranimationexport.h
 * @brief Writes a poser animation as a Second Life .anim file.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * Phoenix Firestorm Viewer Source Code
 * Copyright (c) 2026 Angeldark Raymaker @ Second Life
 * Copyright (c) 2026 Frankk Parisi @ Second Life
 *
 * Building a native motion from keyframes is derived from the Poser Animator work of Frankk Parisi.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * The Phoenix Firestorm Project, Inc., 1831 Oakwood Drive, Fairmont, Minnesota 56031-3225 USA
 * http://www.firestormviewer.org
 * $/LicenseInfo$
 */

#ifndef FS_POSERANIMATIONEXPORT_H
#define FS_POSERANIMATIONEXPORT_H

#include "fsposeranimation.h"

#include <string>

class LLVOAvatar;

namespace FSPoseAnimationExport
{
    /// <summary>
    /// Writes the animation as a .anim file, which Second Life accepts through 'Build > Upload > Animation'.
    /// </summary>
    /// <param name="animation">The animation. Its rotations must be from rest (zero-based), not from a starting pose.</param>
    /// <param name="avatar">The avatar posed to make it; supplies each joint's default position.</param>
    /// <param name="path">The full path to write. An existing file is not overwritten: remove it first.</param>
    /// <param name="fileSize">Receives the size of the file written, in bytes.</param>
    /// <param name="error">Receives a short reason on failure.</param>
    /// <returns>True if the file was written.</returns>
    /// <remarks>
    /// Each joint keeps the key times of its own track. Scale is not part of the format, so is not written.
    /// </remarks>
    bool writeAnim(const FSPoseAnimation& animation, LLVOAvatar* avatar, const std::string& path, S32& fileSize, std::string& error);
}

#endif // FS_POSERANIMATIONEXPORT_H
