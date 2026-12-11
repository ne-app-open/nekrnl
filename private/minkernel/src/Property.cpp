// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org)
// Licensed under the Apache License, Version 2.0 (see LICENSE file)
// Official repository: https://github.com/ne-app-eu/krnl

#include <CFKit/Property.h>

namespace Ne::Kernel::CF {

/***********************************************************************************/
/// @brief Destructor.
/***********************************************************************************/
Property::~Property() = default;

/***********************************************************************************/
/// @brief Constructor.
/***********************************************************************************/
Property::Property() = default;

/***********************************************************************************/
/// @brief Check if property's name equals to name.
/// @param name string to check.
/***********************************************************************************/
Bool Property::StringEquals(KBasicString<>& name) {
  return this->fName && this->fName == name;
}

/***********************************************************************************/
/// @brief Gets the key (name) of property.
/***********************************************************************************/
KBasicString<>& Property::GetKey() {
  return this->fName;
}

/***********************************************************************************/
/// @brief Gets the value of the property.
/***********************************************************************************/
PropertyId& Property::GetValue() {
  return fValue;
}

} // namespace Ne::Kernel::CF
