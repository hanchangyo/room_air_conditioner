### **13.3. Room Air Conditioner**

This defines conformance to the Room Air Conditioner device type. A Room Air Conditioner is a device with the primary function of controlling the air temperature in a single room.

#### **13.3.1. Room Air Conditioner Architecture**

A Room Air Conditioner is a device which at a minimum is capable of being turned on and off and of controlling the temperature in the living space. A Room Air Conditioner MAY also support additional capabilities via endpoint composition. See Section 13.3.5, “Device Type Requirements” for typical device types.  
The following diagram shows an example Room Air Conditioner consisting of a parent endpoint that is the Room Air Conditioner device type and several child endpoints providing additional capabilities.

#### **13.3.2. Revision History**

| Revision | Description |
| :---- | :---- |
| 1 | Initial revision |
| 2 | Thermostat User Interface Configuration cluster added; Updated the Scenes cluster to Scenes Management with Cluster ID: 0x0062 |

#### **13.3.3. Classification**

| ID | Device Name | Superset Of | Class | Scope |
| :---- | :---- | :---- | :---- | :---- |
| 0x0072 | Room Air Conditioner |  | Simple | Endpoint |

#### **13.3.4. Conditions**

See the Base Device Type definition for conformance tags.

#### **13.3.5. Device Type Requirements**

A Room Air Conditioner is composed of other device types listed in this table. All devices used in compositions SHALL adhere to the disambiguation and superset requirements of the System Model.

| ID | Name | Constraint | Conformance |
| :---- | :---- | :---- | :---- |
| 0x0302 | Temperature Sensor |  | O |
| 0x0307 | Humidity Sensor |  | O |

#### **13.3.6. Cluster Requirements**

Each endpoint supporting this device type SHALL include these clusters based on the conformance defined below.

| ID | Cluster | Client/Server | Conformance |
| :---- | :---- | :---- | :---- |
| 0x0003 | Identify | Server | M |
| 0x0004 | Groups | Server | O |
| 0x0006 | On/Off | Server | M |
| 0x0062 | Scenes Management | Server | O |
| 0x0201 | Thermostat | Server | M |
| 0x0202 | Fan Control | Server | O |
| 0x0204 | Thermostat User Interface Configuration | Server | O |
| 0x0402 | Temperature Measurement | Server | O |
| 0x0405 | Relative Humidity Measurement | Server | O |

#### **13.3.7. Cluster Restrictions**

##### **13.3.7.1. On/Off Cluster (Server) Clarifications**

As indicated in the Element Requirements section below, the DF (Dead Front) feature is required for the On/Off cluster in this device type. See the "DeadFrontBehavior feature" section in the On/Off cluster description for detailed requirements. The "dead front" state is linked to the OnOff attribute in the On/Off cluster having the value False. Thus, the Off command of the On/Off cluster SHALL move the device into the "dead front" state, the On command of the On/Off cluster SHALL bring the device out of the "dead front" state, and the device SHALL adhere with the associated requirements on subscription handling and event reporting.

##### 

##### **13.3.7.2. Best Effort Attribute Values in "Dead Front" State**

When in "dead front", should the operational values of the cluster attributes not be available or accessible, the following are the RECOMMENDED best effort values for per cluster attributes when responding to a new subscription request or a read request. Attributes not listed have no change in their defined or expected values.

| Cluster Name | Attribute | Fallback |
| :---- | :---- | :---- |
| Thermostat | LocalTemperature | null |
| Temperature Measurement | MeasuredValue | null |
| Relative Humidity Measurement | MeasuredValue | null |
| Fan Control | SpeedSetting | null |
| Fan Control | PercentSetting | null |

#### 

#### **13.3.8. Element Requirements**

This lists qualities and conformance that override the cluster specification requirements. A blank table cell means there is no change to that item and the value from the cluster specification applies.

| ID | Cluster | Element | Name | Constraint | Access | Conformance |
| :---- | :---- | :---- | :---- | :---- | :---- | :---- |
| 0x0006 | On/Off | Feature  | DeadFrontBehavior |  |  | M |
| 0x0204 | Thermostat User Interface Configuration | Attribute | KeypadLockout |  |  | O |

