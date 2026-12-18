/**
 * @file fsposeranimationplayer.h
 * @brief Captures poser animation keyframes from an avatar, and plays them back onto it.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * Phoenix Firestorm Viewer Source Code
 * Copyright (c) 2026 Angeldark Raymaker @ Second Life
 * Copyright (c) 2026 Frankk Parisi @ Second Life
 *
 * Capturing and applying keyframes is derived from the Poser Animator work of Frankk Parisi.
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

#ifndef FS_POSERANIMATIONPLAYER_H
#define FS_POSERANIMATIONPLAYER_H

#include "fsposeranimation.h"
#include "fsposeranimator.h"
#include "llframetimer.h"

#include <optional>

class LLVOAvatar;

/// <summary>
/// Owns a poser animation, and is the only thing that moves poses between it and an avatar.
/// </summary>
/// <remarks>
/// Has no UI. It borrows the poser's animator (the floater owns that and outlives this) to read and write joints.
/// </remarks>
class FSPoseAnimationPlayer
{
public:
    explicit FSPoseAnimationPlayer(FSPoserAnimator& animator);

    FSPoseAnimation&       animation() { return mAnimation; }
    const FSPoseAnimation& animation() const { return mAnimation; }

    /// <summary>
    /// Stops playing, empties the animation, and creates the default tracks (body, face, hands and misc).
    /// </summary>
    void newAnimation();

    /// <summary>
    /// Writes the animation and what is known of its rest reference, for saving with a pose.
    /// </summary>
    LLSD saveProject() const;

    /// <summary>
    /// Replaces the animation with one written by saveProject(). Stops playing. Does not touch the avatar.
    /// </summary>
    /// <returns>False, changing nothing, if the data is not an animation or its tracks are not the ones we have.</returns>
    /// <remarks>The tracks must match the current ones by name and order, as bone groups can not yet be changed.</remarks>
    bool loadProject(const LLSD& project);

    /// <summary>
    /// Reads the current edits of the joints of one track from the avatar. Joints the avatar is not posing, or that have no edit, are left out.
    /// </summary>
    /// <param name="avatar">The avatar being posed.</param>
    /// <param name="trackIndex">The track whose joints to read.</param>
    /// <param name="savingToBvh">Whether the poser is working from zero-based rotations (see the 'Write BVH' option).</param>
    /// <param name="pose">Receives the joints' edits.</param>
    /// <returns>True if there was such a track.</returns>
    /// <remarks>The first capture of an animation settles whether its rotations are from rest, and that stays for the animation.</remarks>
    bool captureTrack(LLVOAvatar* avatar, S32 trackIndex, bool savingToBvh, FSPoseAnimPose& pose);

    /// <summary>
    /// Whether the keys were captured from rest (zero-based rotations), which exporting needs.
    /// </summary>
    bool rotationsAreFromRest() const { return mRotationsFromRest.value_or(false); }

    /// <summary>
    /// Poses the avatar as the animation is at the supplied time.
    /// </summary>
    void applyTime(LLVOAvatar* avatar, F32 time);

    /// <summary>
    /// Starts playing from the supplied time. Call update() each frame.
    /// </summary>
    void play(F32 fromTime);
    void stop() { mPlaying = false; }
    bool isPlaying() const { return mPlaying; }
    F32  getPlayTime() const { return mPlayTime; }

    /// <summary>
    /// Advances playback, and poses the avatar to suit. Honours the loop settings.
    /// </summary>
    /// <returns>True while still playing, false when not playing or just finished.</returns>
    bool update(LLVOAvatar* avatar);

private:
    void applyPose(LLVOAvatar* avatar, const FSPoseAnimPose& pose);

    FSPoserAnimator&      mAnimator;
    FSPoseAnimation       mAnimation;
    std::optional<bool>   mRotationsFromRest;
    LLFrameTimer          mTimer;
    F32                   mPlayOrigin{ 0.f };
    F32                   mPlayTime{ 0.f };
    bool                  mPlaying{ false };
};

#endif // FS_POSERANIMATIONPLAYER_H
