/**
 * @file fsposeranimation.h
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

#ifndef FS_POSERANIMATION_H
#define FS_POSERANIMATION_H

#include "llmath.h"
#include "llquaternion.h"
#include "llsd.h"
#include "v3math.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

/// <summary>
/// One joint's edit at a moment in time: the same Euler rotation, position and scale deltas
/// the poser's pose-saving code produces for a joint. This holds plain data, nothing here needs an avatar.
/// </summary>
struct FSPoseAnimJointEdit
{
    LLVector3 rotation;
    LLVector3 position;
    LLVector3 scale;

    bool isNeutral() const { return rotation.isExactlyZero() && position.isExactlyZero() && scale.isExactlyZero(); }
};

/// <summary>
/// Which of a joint's channels an animation actually moves.
/// Consumers only apply the channels that are animated, so un-animated channels keep whatever the user has posed.
/// </summary>
enum FSPoseAnimChannel : U8
{
    FS_ANIM_CHANNEL_NONE     = 0,
    FS_ANIM_CHANNEL_ROTATION = 1,
    FS_ANIM_CHANNEL_POSITION = 2,
    FS_ANIM_CHANNEL_SCALE    = 4
};

/// The edits of many joints, keyed by internal joint name.
typedef std::map<std::string, FSPoseAnimJointEdit> FSPoseAnimPose;

/// <summary>
/// The animated channels of many joints, keyed by internal joint name.
/// </summary>
typedef std::map<std::string, U8> FSPoseAnimChannels;

/// <summary>
/// A keyframe: a moment in seconds, and the edits of the joints it controls.
/// A joint that is in the track but absent from the keyframe is neutral (no edit) at that moment.
/// </summary>
struct FSPoseAnimKeyframe
{
    F32          time{ 0.f };
    FSPoseAnimPose joints;
};

/// <summary>
/// A timeline for one collection of joints. Keys are kept sorted by time and never closer than MIN_KEY_SPACING.
/// A track only ever stores the joints it owns.
/// </summary>
class FSPoseAnimTrack
{
public:
    /// The closest two keys of one track may be, in seconds.
    static constexpr F32 MIN_KEY_SPACING = 0.01f;
    /// The most keys one track may hold.
    static constexpr S32 MAX_KEYS = 60;

    FSPoseAnimTrack() = default;
    FSPoseAnimTrack(std::string name, std::set<std::string> joints);

    const std::string&              getName() const { return mName; }
    void                            setName(const std::string& name) { mName = name; }
    const std::set<std::string>&    getJoints() const { return mJoints; }
    const std::vector<FSPoseAnimKeyframe>& getKeys() const { return mKeys; }
    S32                             getKeyCount() const { return static_cast<S32>(mKeys.size()); }
    /// Gets the animated channels of each joint of this track. Joints that never move are absent.
    const FSPoseAnimChannels&       getChannels() const { return mChannels; }
    /// Gets the time of the last key, or zero when there are none.
    F32                             getEndTime() const { return mKeys.empty() ? 0.f : mKeys.back().time; }

    /// <summary>
    /// Replaces the joints this track owns. Joints no longer owned are removed from every key.
    /// </summary>
    void setJoints(std::set<std::string> joints);

    /// <summary>
    /// Gets the index of the key at the supplied time (within MIN_KEY_SPACING), or -1.
    /// </summary>
    S32 findKey(F32 time) const;

    /// <summary>
    /// Adds a key at the supplied time, or replaces the key already there. Only joints this track owns are kept.
    /// </summary>
    /// <returns>The index of the key.</returns>
    S32 setKey(F32 time, const FSPoseAnimPose& joints);

    /// <summary>
    /// Replaces the joints of the key at the index, keeping its time.
    /// </summary>
    /// <returns>True if there was a key at that index.</returns>
    bool replaceKeyJoints(S32 index, const FSPoseAnimPose& joints);

    /// <summary>
    /// Deletes the key at the index.
    /// </summary>
    /// <returns>True if there was a key at that index.</returns>
    bool removeKey(S32 index);

    /// <summary>
    /// Moves the key at the index to a new time, keeping the keys sorted.
    /// Refuses (and changes nothing) if another key is within MIN_KEY_SPACING of the new time.
    /// </summary>
    /// <returns>The key's new index, or -1 if it could not move.</returns>
    S32 moveKey(S32 index, F32 newTime);

    /// <summary>
    /// Blends the keys at the supplied time, writing an edit for each animated joint of this track into the pose.
    /// </summary>
    /// <remarks>
    /// Before the first key the first key holds, after the last key the last holds. Between two keys,
    /// rotations are slerped and positions and scales linearly interpolated.
    /// Channels not listed in getChannels() are left zero, and should be ignored.
    /// </remarks>
    void sample(F32 time, FSPoseAnimPose& pose) const;

private:
    void rebuildChannels();

    std::string                     mName;
    std::set<std::string>           mJoints;
    std::vector<FSPoseAnimKeyframe> mKeys;
    FSPoseAnimChannels              mChannels;
};

/// <summary>
/// Settings of the animation as a whole.
/// </summary>
struct FSPoseAnimSettings
{
    std::string name;
    F32         length{ 10.f };
    F32         fps{ 30.f };
    bool        loop{ false };
    F32         loopIn{ 0.f };
    F32         loopOut{ 10.f };
    S32         priority{ 4 };
    F32         easeIn{ 0.8f };
    F32         easeOut{ 0.8f };
    S32         handPose{ 1 };
};

/// <summary>
/// A whole animation: settings plus any number of tracks. Tracks never share a joint,
/// so blending the tracks separately and combining the results never has a conflict to resolve.
/// </summary>
class FSPoseAnimation
{
public:
    /// The shortest an animation may be, in seconds.
    static constexpr F32 MIN_LENGTH = 0.1f;
    /// The longest an animation may be, in seconds. Second Life will not accept longer.
    static constexpr F32 MAX_LENGTH = 60.f;

    const FSPoseAnimSettings&       getSettings() const { return mSettings; }
    F32                             getLength() const { return mSettings.length; }
    S32                             getTrackCount() const { return static_cast<S32>(mTracks.size()); }
    const FSPoseAnimTrack*          getTrack(S32 index) const;
    /// Gets the time of the last key of any track, or zero when there are none.
    F32                             getEndTime() const;
    S32                             getKeyCount() const;
    bool                            isEmpty() const { return getKeyCount() == 0; }

    void setName(const std::string& name) { mSettings.name = name; }
    void setFps(F32 fps);
    void setPriority(S32 priority);
    void setEase(F32 easeIn, F32 easeOut);
    void setHandPose(S32 handPose) { mSettings.handPose = handPose; }

    /// <summary>
    /// Sets the length. It is limited to between MIN_LENGTH and MAX_LENGTH, and never shorter than the last key.
    /// The loop points are held within the new length.
    /// </summary>
    void setLength(F32 length);

    /// <summary>
    /// Sets whether to loop, and the loop points. Points are ordered and held within the length.
    /// </summary>
    void setLoop(bool loop, F32 loopIn, F32 loopOut);

    /// <summary>
    /// Adds a track. Fails if the name is empty or in use, or if any joint already belongs to another track.
    /// </summary>
    /// <returns>The track's index, or -1 on failure.</returns>
    S32 addTrack(const std::string& name, const std::set<std::string>& joints);

    /// <summary>
    /// Deletes the track and its keys.
    /// </summary>
    bool removeTrack(S32 index);

    /// <summary>
    /// Renames the track. Fails if the name is empty or in use by a different track.
    /// </summary>
    bool renameTrack(S32 index, const std::string& name);

    /// <summary>
    /// Replaces a track's joints. Fails, changing nothing, if any joint already belongs to another track.
    /// Keys of joints that are dropped lose those joints.
    /// </summary>
    bool setTrackJoints(S32 index, const std::set<std::string>& joints);

    /// <summary>
    /// Gets the index of the track that owns the joint, or -1.
    /// </summary>
    S32 findTrackForJoint(const std::string& jointName) const;
    S32 findTrackByName(const std::string& name) const;

    /// <summary>
    /// Adds or replaces the key of a track at the time. The length grows to hold the key.
    /// Only joints the track owns are kept.
    /// </summary>
    /// <returns>The index of the key within the track, or -1 if there is no such track.</returns>
    S32 setKey(S32 trackIndex, F32 time, const FSPoseAnimPose& joints);
    bool replaceKeyJoints(S32 trackIndex, S32 keyIndex, const FSPoseAnimPose& joints);
    bool removeKey(S32 trackIndex, S32 keyIndex);

    /// <summary>
    /// Moves a key. The length grows to hold it.
    /// </summary>
    /// <returns>The key's new index within the track, or -1 if it could not move.</returns>
    S32 moveKey(S32 trackIndex, S32 keyIndex, F32 newTime);

    /// <summary>
    /// Blends every track at the supplied time (held within 0 to the length) into one pose.
    /// </summary>
    /// <remarks>Because no two tracks share a joint, the order of tracks does not matter.</remarks>
    void sample(F32 time, FSPoseAnimPose& pose) const;

    /// <summary>
    /// Gets the animated channels of every joint of every track.
    /// </summary>
    FSPoseAnimChannels getChannels() const;

    /// <summary>
    /// Removes all tracks and keys, and restores the default settings.
    /// </summary>
    void clear();

    /// <summary>
    /// Writes the whole animation (settings, tracks and keys) as LLSD, for saving with a pose.
    /// </summary>
    LLSD toLLSD() const;

    /// <summary>
    /// Replaces this animation with one read from LLSD written by toLLSD(). Reads defensively: bad values are
    /// clamped or skipped, so the usual rules (disjoint tracks, key spacing, limits) hold for whatever was read.
    /// </summary>
    /// <param name="data">The LLSD to read.</param>
    /// <param name="isJointKnown">Says whether a joint name is one the poser has; unknown joints are dropped. Optional.</param>
    /// <returns>False, changing nothing, if the data is not an animation.</returns>
    bool fromLLSD(const LLSD& data, const std::function<bool(const std::string&)>& isJointKnown = nullptr);

private:
    bool isTrackIndexValid(S32 index) const { return index >= 0 && index < static_cast<S32>(mTracks.size()); }
    void clampLoopToLength();

    FSPoseAnimSettings           mSettings;
    std::vector<FSPoseAnimTrack> mTracks;
};

#endif // FS_POSERANIMATION_H
