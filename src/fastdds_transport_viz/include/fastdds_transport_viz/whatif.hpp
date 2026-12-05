// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// `transport_viz whatif DOCUMENT --set KEY=VALUE` (#250): the decision rules run again on the
// endpoints of a saved document after a setting of them was edited. Nothing is observed.

#ifndef FASTDDS_TRANSPORT_VIZ__WHATIF_HPP_
#define FASTDDS_TRANSPORT_VIZ__WHATIF_HPP_

#include <optional>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// A setting that cannot be used: bad syntax, an unknown key or value, one that is not
/// simulated, one that selects nothing in the document, one the document does not say enough
/// about. The message starts with "--set <the setting>: ".
class WhatIfError : public std::runtime_error
{
public:
  using std::runtime_error::runtime_error;
};

/// One --set KEY=VALUE[@topic=REGEX][@node=REGEX][@role=writer|reader].
struct Setting
{
  enum class Key { Reliability, Durability, DataSharingOff, BuiltinTransportsUdpv4 } key;
  std::string value;                // reliability, durability: as in EndpointQos
  std::optional<std::regex> topic;  // searched in the ROS name, else the DDS name
  std::optional<std::regex> node;   // searched in the node name; never matches an unknown one
  std::optional<bool> writer;       // unset: both roles
  std::string text;                 // as given
};

/// What a setting was applied to.
struct SettingEffect
{
  std::string text;
  size_t participants{0};
  size_t endpoints{0};
};

/// Parse the value of --set. Throws WhatIfError.
Setting parse_setting(const std::string & text);

/// Put back what decide() reads of an endpoint and its JSON does not carry: the SHM ports and
/// their visibility out of `participants`, and the locators Fast DDS < 2.10 hid out of the
/// same-host-locators-hidden or local-locators-hidden of a stored pair.
void restore_decision_inputs(Snapshot & snap);

/// The pairs whose stored transport is not the one decide() gives now; `first` names the first.
/// A pair whose transport was measured otherwise (datasharing-not-used) is not compared.
size_t replay_mismatches(const Snapshot & snap, std::string & first);

/// Forget what was measured: it says nothing of another setting.
void strip_measurements(Snapshot & snap);

/// Apply the settings to `snap.endpoints` in order (the last one wins where two overlap).
/// Throws WhatIfError.
std::vector<SettingEffect> apply_settings(Snapshot & snap, const std::vector<Setting> & settings);

/// Predict the pairs listed in `snap.topics` with the settings, against a prediction of the same
/// pairs without them; none is added, because a document is a view. A pair that moves is `likely`
/// and carries whatif-setting; the others keep their transport, locator and warnings, though a
/// reason may be one of the settings. `snap.changes` holds the moves. Strips the measurements;
/// restore_decision_inputs() comes first. Throws WhatIfError.
std::vector<SettingEffect> what_if(Snapshot & snap, const std::vector<Setting> & settings);

/// After what_if(): the pairs that moved to no transport where a side with nothing but SHM
/// locators may have a UDPv4 locator that Fast DDS < 2.10 hid. A document tells it only by a
/// same-host-locators-hidden on one of its pairs. `before` are the endpoints without the settings:
/// one that announces more than SHM shows that the locators of its host were not hidden.
size_t hidden_locator_doubts(const Snapshot & snap, const std::vector<Endpoint> & before);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__WHATIF_HPP_
