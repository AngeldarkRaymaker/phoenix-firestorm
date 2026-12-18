/**
 * @file fsposeranimationplayer.cpp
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

#include "llviewerprecompiledheaders.h"

#include "fsposeranimationplayer.h"

#include "llvoavatar.h"

#include <cmath>

namespace
{
    /// The names of the default tracks, in the order the poser shows them.
    const char* const TRACK_BODY  = "Body";
    const char* const TRACK_FACE  = "Face";
    const char* const TRACK_HANDS = "Hands";
    const char* const TRACK_MISC  = "Misc";
}

FSPoseAnimationPlayer::FSPoseAnimationPlayer(FSPoserAnimator& animator) : mAnimator(animator)
{
    newAnimation();
}

LLSD FSPoseAnimationPlayer::saveProject() const
{
    LLSD project = mAnimation.toLLSD();
    if (mRotationsFromRest.has_value())
        project["from_rest"] = *mRotationsFromRest;
    return project;
}

bool FSPoseAnimationPlayer::loadProject(const LLSD& project)
{
    FSPoseAnimation loaded;
    if (!loaded.fromLLSD(project, [this](const std::string& jointName) { return mAnimator.getPoserJointByName(jointName) != nullptr; }))
        return false;

    if (loaded.getTrackCount() != mAnimation.getTrackCount())
        return false;

    for (S32 index = 0; index < loaded.getTrackCount(); ++index)
    {
        if (loaded.getTrack(index)->getName() != mAnimation.getTrack(index)->getName())
            return false;
    }

    mPlaying   = false;
    mAnimation = std::move(loaded);

    mRotationsFromRest.reset();
    if (project.has("from_rest"))
        mRotationsFromRest = project["from_rest"].asBoolean();

    return true;
}

void FSPoseAnimationPlayer::newAnimation()
{
    mPlaying = false;
    mRotationsFromRest.reset();
    mAnimation.clear();

    std::set<std::string> body, face, hands, misc;
    for (const auto& joint : mAnimator.PoserJoints)
    {
        const std::string& name = joint.jointName();
        if (name.empty())
            continue;

        switch (joint.boneType())
        {
            case WHOLEAVATAR:
            case BODY:
                body.insert(name);
                break;
            case FACE:
                face.insert(name);
                break;
            case HANDS:
                hands.insert(name);
                break;
            case MISC:
                misc.insert(name);
                break;
            default:
                // collision volumes are not animated
                break;
        }
    }

    mAnimation.addTrack(TRACK_BODY, body);
    mAnimation.addTrack(TRACK_FACE, face);
    mAnimation.addTrack(TRACK_HANDS, hands);
    mAnimation.addTrack(TRACK_MISC, misc);
}

bool FSPoseAnimationPlayer::captureTrack(LLVOAvatar* avatar, S32 trackIndex, bool savingToBvh, FSPoseAnimPose& pose)
{
    pose.clear();
    const FSPoseAnimTrack* track = mAnimation.getTrack(trackIndex);
    if (!avatar || !track)
        return false;

    if (!mRotationsFromRest.has_value())
        mRotationsFromRest = savingToBvh;

    for (const std::string& name : track->getJoints())
    {
        const FSPoserAnimator::FSPoserJoint* joint = mAnimator.getPoserJointByName(name);
        if (!joint || !mAnimator.isPosingAvatarJoint(avatar, *joint))
            continue;

        // The same deltas the poser's own pose saving uses.
        FSPoseAnimJointEdit edit;
        bool                baseZero = false;
        bool                userZero = false;
        if (mAnimator.tryGetJointSaveVectors(avatar, *joint, &edit.rotation, &edit.position, &edit.scale, &baseZero, &userZero)
            && !edit.isNeutral())
        {
            pose.emplace(name, edit);
        }
    }
    return true;
}

void FSPoseAnimationPlayer::applyTime(LLVOAvatar* avatar, F32 time)
{
    FSPoseAnimPose pose;
    mAnimation.sample(time, pose);
    applyPose(avatar, pose);
}

void FSPoseAnimationPlayer::applyPose(LLVOAvatar* avatar, const FSPoseAnimPose& pose)
{
    if (!avatar)
        return;

    const bool                fromRest = mRotationsFromRest.value_or(false);
    const FSPoseAnimJointEdit neutral;

    // Only joints the animation moves are touched, and only in the channels it moves
    for (const auto& [name, channels] : mAnimation.getChannels())
    {
        const FSPoserAnimator::FSPoserJoint* joint = mAnimator.getPoserJointByName(name);
        if (!joint || !mAnimator.isPosingAvatarJoint(avatar, *joint))
            continue;

        FSPoseAnimJointEdit current;
        bool                baseZero = false;
        bool                userZero = false;
        if (!mAnimator.tryGetJointSaveVectors(avatar, *joint, &current.rotation, &current.position, &current.scale, &baseZero, &userZero))
            continue;

        const auto                 found = pose.find(name);
        const FSPoseAnimJointEdit& edit  = found == pose.end() ? neutral : found->second;

        if ((channels & FS_ANIM_CHANNEL_ROTATION)
            && ((fromRest && !baseZero) || (edit.rotation - current.rotation).lengthSquared() > 1.e-12f))
        {
            mAnimator.loadJointRotation(avatar, joint, fromRest || baseZero, fromRest || userZero, edit.rotation);
        }
        if ((channels & FS_ANIM_CHANNEL_POSITION) && edit.position != current.position)
            mAnimator.loadJointPosition(avatar, joint, true, edit.position);
        if ((channels & FS_ANIM_CHANNEL_SCALE) && edit.scale != current.scale)
            mAnimator.loadJointScale(avatar, joint, true, edit.scale);
    }
}

void FSPoseAnimationPlayer::play(F32 fromTime)
{
    const F32 length = mAnimation.getLength();
    mPlayOrigin      = fromTime >= length ? 0.f : llmax(fromTime, 0.f);
    mPlayTime        = mPlayOrigin;
    mTimer.reset();
    mTimer.start();
    mPlaying = true;
}

bool FSPoseAnimationPlayer::update(LLVOAvatar* avatar)
{
    if (!mPlaying)
        return false;

    if (!avatar || mAnimation.isEmpty())
    {
        mPlaying = false;
        return false;
    }

    const FSPoseAnimSettings& settings = mAnimation.getSettings();
    F32                       time     = mPlayOrigin + mTimer.getElapsedTimeF32();

    const F32  loopEnd = settings.loopOut > settings.loopIn ? settings.loopOut : settings.length;
    const F32  span    = loopEnd - settings.loopIn;
    if (settings.loop && span > 0.f && time >= loopEnd)
    {
        // keep any overshoot, so loops don't drift
        time        = settings.loopIn + std::fmod(time - settings.loopIn, span);
        mPlayOrigin = time;
        mTimer.reset();
        mTimer.start();
    }
    else if (!settings.loop && time >= settings.length)
    {
        mPlayTime = settings.length;
        applyTime(avatar, mPlayTime);
        mPlaying = false;
        return false;
    }

    mPlayTime = time;
    applyTime(avatar, mPlayTime);
    return true;
}
