/**
 * @file fsposeranimation.cpp
 * @brief Keyframed animation model for the poser: bone-group tracks, keyframes and blending.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * Phoenix Firestorm Viewer Source Code
 * Copyright (c) 2026 Angeldark Raymaker @ Second Life
 * Copyright (c) 2026 Frankk Parisi @ Second Life
 *
 * Keyframe capture, interpolation and the animation settings are derived from the
 * Poser Animator work of Frankk Parisi.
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

#include "fsposeranimation.h"

#include <algorithm>
#include <cmath>

namespace
{
    LLQuaternion eulerToQuaternion(const LLVector3& euler)
    {
        LLQuaternion rotation;
        rotation.setEulerAngles(euler.mV[VX], euler.mV[VY], euler.mV[VZ]);
        return rotation;
    }

    LLVector3 quaternionToEuler(const LLQuaternion& rotation)
    {
        LLVector3 euler;
        rotation.getEulerAngles(&euler.mV[VX], &euler.mV[VY], &euler.mV[VZ]);
        return euler;
    }

    const FSPoseAnimJointEdit NEUTRAL_EDIT;

    const FSPoseAnimJointEdit& editOrNeutral(const FSPoseAnimKeyframe& key, const std::string& jointName)
    {
        const auto found = key.joints.find(jointName);
        return found == key.joints.end() ? NEUTRAL_EDIT : found->second;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// FSPoseAnimTrack
// ---------------------------------------------------------------------------------------------------------------------

FSPoseAnimTrack::FSPoseAnimTrack(std::string name, std::set<std::string> joints) :
    mName(std::move(name)),
    mJoints(std::move(joints))
{
}

void FSPoseAnimTrack::setJoints(std::set<std::string> joints)
{
    mJoints = std::move(joints);

    for (auto& key : mKeys)
    {
        for (auto it = key.joints.begin(); it != key.joints.end();)
        {
            if (mJoints.count(it->first) == 0)
                it = key.joints.erase(it);
            else
                ++it;
        }
    }
    rebuildChannels();
}

S32 FSPoseAnimTrack::findKey(F32 time) const
{
    for (S32 index = 0; index < getKeyCount(); ++index)
    {
        if (fabsf(mKeys[index].time - time) < MIN_KEY_SPACING)
            return index;
    }
    return -1;
}

S32 FSPoseAnimTrack::setKey(F32 time, const FSPoseAnimPose& joints)
{
    time = llmax(time, 0.f);

    FSPoseAnimKeyframe key;
    key.time = time;
    for (const auto& [name, edit] : joints)
    {
        if (mJoints.count(name) != 0)
            key.joints.emplace(name, edit);
    }

    S32 index = findKey(time);
    if (index >= 0)
    {
        // keep the time the key already has, so repeated captures near one key don't make it creep
        key.time = mKeys[index].time;
        mKeys[index] = std::move(key);
    }
    else
    {
        auto insertAt = std::lower_bound(mKeys.begin(), mKeys.end(), time,
                                         [](const FSPoseAnimKeyframe& existing, F32 t) { return existing.time < t; });
        index = static_cast<S32>(insertAt - mKeys.begin());
        mKeys.insert(insertAt, std::move(key));
    }

    rebuildChannels();
    return index;
}

bool FSPoseAnimTrack::replaceKeyJoints(S32 index, const FSPoseAnimPose& joints)
{
    if (index < 0 || index >= getKeyCount())
        return false;

    auto& key = mKeys[index];
    key.joints.clear();
    for (const auto& [name, edit] : joints)
    {
        if (mJoints.count(name) != 0)
            key.joints.emplace(name, edit);
    }

    rebuildChannels();
    return true;
}

bool FSPoseAnimTrack::removeKey(S32 index)
{
    if (index < 0 || index >= getKeyCount())
        return false;

    mKeys.erase(mKeys.begin() + index);
    rebuildChannels();
    return true;
}

S32 FSPoseAnimTrack::moveKey(S32 index, F32 newTime)
{
    if (index < 0 || index >= getKeyCount())
        return -1;

    newTime = llmax(newTime, 0.f);
    for (S32 other = 0; other < getKeyCount(); ++other)
    {
        if (other != index && fabsf(mKeys[other].time - newTime) < MIN_KEY_SPACING)
            return -1;
    }

    FSPoseAnimKeyframe key = std::move(mKeys[index]);
    mKeys.erase(mKeys.begin() + index);
    key.time = newTime;

    auto insertAt = std::lower_bound(mKeys.begin(), mKeys.end(), newTime,
                                     [](const FSPoseAnimKeyframe& existing, F32 t) { return existing.time < t; });
    const S32 newIndex = static_cast<S32>(insertAt - mKeys.begin());
    mKeys.insert(insertAt, std::move(key));
    return newIndex;
}

void FSPoseAnimTrack::sample(F32 time, FSPoseAnimPose& pose) const
{
    if (mKeys.empty() || mChannels.empty())
        return;

    const FSPoseAnimKeyframe* from = nullptr;
    const FSPoseAnimKeyframe* to   = nullptr;
    F32 amount = 0.f;

    const auto next = std::lower_bound(mKeys.begin(), mKeys.end(), time,
                                       [](const FSPoseAnimKeyframe& key, F32 t) { return key.time < t; });
    if (next == mKeys.begin())
    {
        from = to = &mKeys.front();
    }
    else if (next == mKeys.end())
    {
        from = to = &mKeys.back();
    }
    else
    {
        to = &*next;
        from = &*(next - 1);
        const F32 span = to->time - from->time;
        amount = span > 0.f ? (time - from->time) / span : 1.f;
    }

    for (const auto& [name, channels] : mChannels)
    {
        const FSPoseAnimJointEdit& a = editOrNeutral(*from, name);
        const FSPoseAnimJointEdit& b = editOrNeutral(*to, name);
        FSPoseAnimJointEdit&       out = pose[name];

        if (from == to || amount <= 0.f)
        {
            out = a;
        }
        else if (amount >= 1.f)
        {
            out = b;
        }
        else
        {
            if (channels & FS_ANIM_CHANNEL_ROTATION)
                out.rotation = quaternionToEuler(slerp(amount, eulerToQuaternion(a.rotation), eulerToQuaternion(b.rotation)));
            if (channels & FS_ANIM_CHANNEL_POSITION)
                out.position = lerp(a.position, b.position, amount);
            if (channels & FS_ANIM_CHANNEL_SCALE)
                out.scale = lerp(a.scale, b.scale, amount);
        }
    }
}

void FSPoseAnimTrack::rebuildChannels()
{
    mChannels.clear();
    for (const auto& key : mKeys)
    {
        for (const auto& [name, edit] : key.joints)
        {
            if (edit.isNeutral())
                continue;

            U8& channels = mChannels[name];
            if (!edit.rotation.isExactlyZero())
                channels |= FS_ANIM_CHANNEL_ROTATION;
            if (!edit.position.isExactlyZero())
                channels |= FS_ANIM_CHANNEL_POSITION;
            if (!edit.scale.isExactlyZero())
                channels |= FS_ANIM_CHANNEL_SCALE;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// FSPoseAnimation
// ---------------------------------------------------------------------------------------------------------------------

const FSPoseAnimTrack* FSPoseAnimation::getTrack(S32 index) const
{
    return isTrackIndexValid(index) ? &mTracks[index] : nullptr;
}

F32 FSPoseAnimation::getEndTime() const
{
    F32 end = 0.f;
    for (const auto& track : mTracks)
        end = llmax(end, track.getEndTime());
    return end;
}

S32 FSPoseAnimation::getKeyCount() const
{
    S32 count = 0;
    for (const auto& track : mTracks)
        count += track.getKeyCount();
    return count;
}

void FSPoseAnimation::setFps(F32 fps)
{
    mSettings.fps = llclamp(fps, 1.f, 60.f);
}

void FSPoseAnimation::setPriority(S32 priority)
{
    mSettings.priority = llclamp(priority, 0, 6);
}

void FSPoseAnimation::setEase(F32 easeIn, F32 easeOut)
{
    mSettings.easeIn  = llmax(easeIn, 0.f);
    mSettings.easeOut = llmax(easeOut, 0.f);
}

void FSPoseAnimation::setLength(F32 length)
{
    mSettings.length = llclamp(llmax(length, getEndTime()), MIN_LENGTH, MAX_LENGTH);
    clampLoopToLength();
}

void FSPoseAnimation::setLoop(bool loop, F32 loopIn, F32 loopOut)
{
    mSettings.loop    = loop;
    mSettings.loopIn  = loopIn;
    mSettings.loopOut = loopOut;
    clampLoopToLength();
}

void FSPoseAnimation::clampLoopToLength()
{
    mSettings.loopIn  = llclamp(mSettings.loopIn, 0.f, mSettings.length);
    mSettings.loopOut = llclamp(mSettings.loopOut, mSettings.loopIn, mSettings.length);
}

S32 FSPoseAnimation::addTrack(const std::string& name, const std::set<std::string>& joints)
{
    if (name.empty() || findTrackByName(name) >= 0)
        return -1;

    for (const auto& joint : joints)
    {
        if (findTrackForJoint(joint) >= 0)
            return -1;
    }

    mTracks.emplace_back(name, joints);
    return static_cast<S32>(mTracks.size()) - 1;
}

bool FSPoseAnimation::removeTrack(S32 index)
{
    if (!isTrackIndexValid(index))
        return false;

    mTracks.erase(mTracks.begin() + index);
    return true;
}

bool FSPoseAnimation::renameTrack(S32 index, const std::string& name)
{
    if (!isTrackIndexValid(index) || name.empty())
        return false;

    const S32 existing = findTrackByName(name);
    if (existing >= 0 && existing != index)
        return false;

    mTracks[index].setName(name);
    return true;
}

bool FSPoseAnimation::setTrackJoints(S32 index, const std::set<std::string>& joints)
{
    if (!isTrackIndexValid(index))
        return false;

    for (const auto& joint : joints)
    {
        const S32 owner = findTrackForJoint(joint);
        if (owner >= 0 && owner != index)
            return false;
    }

    mTracks[index].setJoints(joints);
    return true;
}

S32 FSPoseAnimation::findTrackForJoint(const std::string& jointName) const
{
    for (S32 index = 0; index < getTrackCount(); ++index)
    {
        if (mTracks[index].getJoints().count(jointName) != 0)
            return index;
    }
    return -1;
}

S32 FSPoseAnimation::findTrackByName(const std::string& name) const
{
    for (S32 index = 0; index < getTrackCount(); ++index)
    {
        if (mTracks[index].getName() == name)
            return index;
    }
    return -1;
}

S32 FSPoseAnimation::setKey(S32 trackIndex, F32 time, const FSPoseAnimPose& joints)
{
    if (!isTrackIndexValid(trackIndex) || time > MAX_LENGTH)
        return -1;

    const S32 keyIndex = mTracks[trackIndex].setKey(time, joints);
    setLength(mSettings.length); // grows to the last key if needed
    return keyIndex;
}

bool FSPoseAnimation::replaceKeyJoints(S32 trackIndex, S32 keyIndex, const FSPoseAnimPose& joints)
{
    return isTrackIndexValid(trackIndex) && mTracks[trackIndex].replaceKeyJoints(keyIndex, joints);
}

bool FSPoseAnimation::removeKey(S32 trackIndex, S32 keyIndex)
{
    return isTrackIndexValid(trackIndex) && mTracks[trackIndex].removeKey(keyIndex);
}

S32 FSPoseAnimation::moveKey(S32 trackIndex, S32 keyIndex, F32 newTime)
{
    if (!isTrackIndexValid(trackIndex) || newTime > MAX_LENGTH)
        return -1;

    const S32 newIndex = mTracks[trackIndex].moveKey(keyIndex, newTime);
    if (newIndex >= 0)
        setLength(mSettings.length);
    return newIndex;
}

void FSPoseAnimation::sample(F32 time, FSPoseAnimPose& pose) const
{
    pose.clear();
    const F32 clamped = llclamp(time, 0.f, mSettings.length);
    for (const auto& track : mTracks)
        track.sample(clamped, pose);
}

FSPoseAnimChannels FSPoseAnimation::getChannels() const
{
    FSPoseAnimChannels channels;
    for (const auto& track : mTracks)
    {
        for (const auto& [name, mask] : track.getChannels())
            channels[name] |= mask;
    }
    return channels;
}

void FSPoseAnimation::clear()
{
    mTracks.clear();
    mSettings = FSPoseAnimSettings();
}

namespace
{
    LLVector3 vectorFromLLSD(const LLSD& value)
    {
        LLVector3 vector;
        if (value.isArray() && value.size() >= 3)
        {
            vector.setValue(value);
            if (!vector.isFinite())
                vector.clear();
        }
        return vector;
    }

    F32 realOr(const LLSD& map, const char* key, F32 fallback)
    {
        if (!map.has(key) || !(map[key].isReal() || map[key].isInteger()))
            return fallback;

        const F32 value = static_cast<F32>(map[key].asReal());
        return std::isfinite(value) ? value : fallback;
    }

    S32 integerOr(const LLSD& map, const char* key, S32 fallback)
    {
        return map.has(key) ? map[key].asInteger() : fallback;
    }
}

LLSD FSPoseAnimation::toLLSD() const
{
    LLSD out;
    out["format"]    = 1;
    out["name"]      = mSettings.name;
    out["length"]    = static_cast<F64>(mSettings.length);
    out["fps"]       = static_cast<F64>(mSettings.fps);
    out["loop"]      = mSettings.loop;
    out["loop_in"]   = static_cast<F64>(mSettings.loopIn);
    out["loop_out"]  = static_cast<F64>(mSettings.loopOut);
    out["priority"]  = mSettings.priority;
    out["ease_in"]   = static_cast<F64>(mSettings.easeIn);
    out["ease_out"]  = static_cast<F64>(mSettings.easeOut);
    out["hand_pose"] = mSettings.handPose;

    LLSD tracks = LLSD::emptyArray();
    for (const FSPoseAnimTrack& track : mTracks)
    {
        LLSD trackData;
        trackData["name"] = track.getName();

        LLSD joints = LLSD::emptyArray();
        for (const std::string& joint : track.getJoints())
            joints.append(joint);
        trackData["joints"] = joints;

        LLSD keys = LLSD::emptyArray();
        for (const FSPoseAnimKeyframe& key : track.getKeys())
        {
            LLSD keyData;
            keyData["time"] = static_cast<F64>(key.time);

            LLSD keyJoints = LLSD::emptyMap();
            for (const auto& [jointName, edit] : key.joints)
            {
                LLSD editData;
                editData["rotation"] = edit.rotation.getValue();
                editData["position"] = edit.position.getValue();
                editData["scale"]    = edit.scale.getValue();
                keyJoints[jointName] = editData;
            }
            keyData["joints"] = keyJoints;
            keys.append(keyData);
        }
        trackData["keys"] = keys;
        tracks.append(trackData);
    }
    out["tracks"] = tracks;
    return out;
}

bool FSPoseAnimation::fromLLSD(const LLSD& data, const std::function<bool(const std::string&)>& isJointKnown)
{
    if (!data.isMap() || !data.has("tracks") || !data["tracks"].isArray())
        return false;

    FSPoseAnimation loaded;
    const LLSD&     tracks = data["tracks"];
    for (auto trackItr = tracks.beginArray(); trackItr != tracks.endArray(); ++trackItr)
    {
        const LLSD& trackData = *trackItr;
        if (!trackData.isMap())
            continue;

        std::set<std::string> joints;
        if (trackData.has("joints") && trackData["joints"].isArray())
        {
            for (auto jointItr = trackData["joints"].beginArray(); jointItr != trackData["joints"].endArray(); ++jointItr)
            {
                const std::string jointName = jointItr->asString();
                if (!jointName.empty() && (!isJointKnown || isJointKnown(jointName)))
                    joints.insert(jointName);
            }
        }

        const S32 trackIndex = loaded.addTrack(trackData["name"].asString(), joints);
        if (trackIndex < 0)
            continue;

        if (!trackData.has("keys") || !trackData["keys"].isArray())
            continue;

        S32 keysRead = 0;
        for (auto keyItr = trackData["keys"].beginArray(); keyItr != trackData["keys"].endArray(); ++keyItr)
        {
            const LLSD& keyData = *keyItr;
            if (!keyData.isMap() || keysRead >= FSPoseAnimTrack::MAX_KEYS)
                continue;

            const F32 time = realOr(keyData, "time", -1.f);
            if (time < 0.f || time > MAX_LENGTH)
                continue;

            FSPoseAnimPose pose;
            if (keyData.has("joints") && keyData["joints"].isMap())
            {
                for (auto editItr = keyData["joints"].beginMap(); editItr != keyData["joints"].endMap(); ++editItr)
                {
                    if (!editItr->second.isMap())
                        continue;

                    FSPoseAnimJointEdit edit;
                    edit.rotation = vectorFromLLSD(editItr->second["rotation"]);
                    edit.position = vectorFromLLSD(editItr->second["position"]);
                    edit.scale    = vectorFromLLSD(editItr->second["scale"]);
                    pose[editItr->first] = edit;
                }
            }

            if (loaded.setKey(trackIndex, time, pose) >= 0)
                ++keysRead;
        }
    }

    const FSPoseAnimSettings defaults;
    loaded.setName(data["name"].asString());
    loaded.setFps(realOr(data, "fps", defaults.fps));
    loaded.setPriority(integerOr(data, "priority", defaults.priority));
    loaded.setEase(realOr(data, "ease_in", defaults.easeIn), realOr(data, "ease_out", defaults.easeOut));
    loaded.setHandPose(integerOr(data, "hand_pose", defaults.handPose));
    loaded.setLength(realOr(data, "length", defaults.length)); // after the keys, which may have grown it
    loaded.setLoop(data.has("loop") && data["loop"].asBoolean(), realOr(data, "loop_in", defaults.loopIn), realOr(data, "loop_out", defaults.loopOut));

    *this = std::move(loaded);
    return true;
}
