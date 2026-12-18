/**
 * @file fsposeranimationexport.cpp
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

#include "llviewerprecompiledheaders.h"

#include "fsposeranimationexport.h"

#include "llkeyframemotion.h"
#include "llvoavatar.h"

#include <utility>
#include <vector>

namespace
{
    /// One joint's keys, ready to become a JointMotion.
    struct JointKeys
    {
        std::string                               jointName;
        std::vector<std::pair<F32, LLQuaternion>> rotations;
        std::vector<std::pair<F32, LLVector3>>    positions;
    };

    /// A rotation curve whose keys are all the same rotation is just a hold: keep the first and last key.
    void collapseConstantRotations(std::vector<std::pair<F32, LLQuaternion>>& keys)
    {
        if (keys.size() <= 2)
            return;

        LLQuaternion first = keys.front().second;
        first.normalize();
        for (auto it = keys.begin() + 1; it != keys.end(); ++it)
        {
            // q and -q are the same rotation, so compare the absolute dot product
            LLQuaternion other = it->second;
            other.normalize();
            if (fabsf(dot(first, other)) < 1.f - 0.0000001f)
                return;
        }

        const F32 lastTime = keys.back().first;
        keys.resize(1);
        keys.emplace_back(lastTime, keys.front().second);
    }

    /// A native motion we assemble from keys, rather than load from an asset.
    class ExportMotion final : public LLKeyframeMotion
    {
    public:
        explicit ExportMotion(const LLUUID& id) : LLKeyframeMotion(id) {}

        ~ExportMotion() override
        {
            // the base class does not own a list we made ourselves
            delete mJointMotionList;
            mJointMotionList = nullptr;
        }

        bool build(const std::vector<JointKeys>& joints, const FSPoseAnimSettings& settings)
        {
            if (joints.empty() || mJointMotionList)
                return false;

            const F32 duration = settings.length;

            mJointMotionList                = new JointMotionList();
            mJointMotionList->mDuration     = duration;
            mJointMotionList->mLoop         = settings.loop;
            mJointMotionList->mLoopInPoint  = llclamp(settings.loopIn, 0.f, duration);
            mJointMotionList->mLoopOutPoint = llclamp(settings.loopOut, mJointMotionList->mLoopInPoint, duration);
            mJointMotionList->mEaseInDuration  = llmax(0.f, settings.easeIn);
            mJointMotionList->mEaseOutDuration = llmax(0.f, settings.easeOut);
            mJointMotionList->mBasePriority    = static_cast<LLJoint::JointPriority>(settings.priority);
            mJointMotionList->mMaxPriority     = static_cast<LLJoint::JointPriority>(settings.priority);
            mJointMotionList->mHandPose        = static_cast<LLHandMotion::eHandPose>(settings.handPose);

            for (const JointKeys& source : joints)
            {
                JointMotion* motion = new JointMotion();
                motion->mJointName  = source.jointName;
                motion->mPriority   = static_cast<LLJoint::JointPriority>(settings.priority);
                motion->mUsage      = 0;
                motion->mRotationCurve.mInterpolationType = IT_LINEAR;
                motion->mPositionCurve.mInterpolationType = IT_LINEAR;

                for (const auto& [time, rotation] : source.rotations)
                    motion->mRotationCurve.mKeys[time] = RotationKey(time, rotation);
                for (const auto& [time, position] : source.positions)
                    motion->mPositionCurve.mKeys[time] = PositionKey(time, position);

                motion->mRotationCurve.mNumKeys = static_cast<S32>(motion->mRotationCurve.mKeys.size());
                motion->mPositionCurve.mNumKeys = static_cast<S32>(motion->mPositionCurve.mKeys.size());
                mJointMotionList->mJointMotionArray.push_back(motion);
            }

            mAssetStatus = ASSET_LOADED;
            return true;
        }
    };
}

bool FSPoseAnimationExport::writeAnim(const FSPoseAnimation& animation, LLVOAvatar* avatar, const std::string& path, S32& fileSize,
                                      std::string& error)
{
    fileSize = 0;
    if (!avatar)
    {
        error = "no avatar";
        return false;
    }

    const FSPoseAnimJointEdit neutral;
    std::vector<JointKeys>    joints;

    for (S32 trackIndex = 0; trackIndex < animation.getTrackCount(); ++trackIndex)
    {
        const FSPoseAnimTrack* track = animation.getTrack(trackIndex);
        for (const auto& [name, channels] : track->getChannels())
        {
            LLJoint* joint = avatar->getJoint(name);
            if (!joint)
                continue;

            JointKeys keys;
            keys.jointName = name;
            for (const FSPoseAnimKeyframe& key : track->getKeys())
            {
                const auto                 found = key.joints.find(name);
                const FSPoseAnimJointEdit& edit  = found == key.joints.end() ? neutral : found->second;

                if (channels & FS_ANIM_CHANNEL_ROTATION)
                {
                    LLQuaternion rotation;
                    rotation.setEulerAngles(edit.rotation.mV[VX], edit.rotation.mV[VY], edit.rotation.mV[VZ]);
                    keys.rotations.emplace_back(key.time, rotation);
                }
                if (channels & FS_ANIM_CHANNEL_POSITION)
                    keys.positions.emplace_back(key.time, joint->getDefaultPosition() + edit.position);
            }
            collapseConstantRotations(keys.rotations);

            if (!keys.rotations.empty() || !keys.positions.empty())
                joints.push_back(std::move(keys));
        }
    }

    if (joints.empty())
    {
        error = "no joint moves in this animation";
        return false;
    }

    LLUUID id;
    id.generate();
    ExportMotion motion(id);
    if (!motion.build(joints, animation.getSettings()))
    {
        error = "could not build the animation";
        return false;
    }

    // dumpToFile() refuses to overwrite, and the caller has already dealt with an existing file
    if (!motion.dumpToFile(path))
    {
        error = "could not write the file";
        return false;
    }

    fileSize = static_cast<S32>(motion.getFileSize());
    return true;
}
