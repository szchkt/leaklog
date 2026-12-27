/*******************************************************************
 This file is part of Leaklog
 Copyright (C) 2008-2026 Matus & Michal Tomlein

 Leaklog is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public Licence
 as published by the Free Software Foundation; either version 2
 of the Licence, or (at your option) any later version.

 Leaklog is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public Licence for more details.

 You should have received a copy of the GNU General Public Licence
 along with Leaklog; if not, write to the Free Software Foundation,
 Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
********************************************************************/

#include "warnings.h"
#include "global.h"
#include "variables.h"

#include <QSqlRecord>
#include <QApplication>
#include <QHash>
#include <QSet>
#include <QUuid>

using namespace Global;

static const QUuid warnings_namespace("70811249-9951-4bdb-a8c3-5df917746843");

// These factors apply only to inspection scheduling. CO2 reports and filters use GWP.
static double inspectionChargeFactor(const QString &refrigerant)
{
    // EU 2024/573, Article 5: each pair of thresholds has the same ratio
    // (5,000 kg CO2e per kg of Annex II, Section 1 gases), including the hermetic minimum.
    // For a fixed blend, list its Annex II mass fraction f only if 5000 * f exceeds
    // the Annex I kg CO2e per kg of blend. Otherwise the CO2 branch governs (e.g. R448A).
    // This lets us select one branch without evaluating both annexes at runtime.
    static const QHash<QString, double> factors = {
        {"R1233zd", 1.00},
        {"R1234yf", 1.00},
        {"R1234ze", 1.00},
        {"R1336mzz(E)", 1.00},
        {"R1336mzz(Z)", 1.00},
        {"R450A", 0.58},
        {"R452B", 0.26},
        {"R454A", 0.65},
        {"R454B", 0.311},
        {"R454C", 0.785},
        {"R455A", 0.755},
        {"R474A", 1.00},
        {"R513A", 0.56},
        {"R514A", 0.747},
        {"R515B", 0.911}
    };
    return factors.value(refrigerant);
}

static int effectiveInspectionInterval(int automatic, int manual)
{
    return !automatic || (manual && manual < automatic) ? manual : automatic;
}

QString Warnings::predefinedUUID(int id)
{
    return QUuid::createUuidV5(warnings_namespace, QString::number(id)).toString().mid(1, 36);
}

bool Warnings::isPredefined(const QString &uuid)
{
    return QUuid(uuid).version() == QUuid::Sha1;
}

bool Warnings::isInspectionIntervalWarning(const QString &uuid)
{
    static const QSet<QString> inspection_interval_warnings = QSet<QString>()
        << predefinedUUID(1200)
        << predefinedUUID(1202)
        << predefinedUUID(1204)
        << predefinedUUID(1205)
        << predefinedUUID(1206)
        << predefinedUUID(1207)
        << predefinedUUID(1210)
        << predefinedUUID(1211)
        << predefinedUUID(1212)
        << predefinedUUID(1213);

    return inspection_interval_warnings.contains(uuid);
}

Warnings::Warnings(bool CO2_equivalent, bool enabled_only, QVariantMap circuit_attributes, int scope):
    MTSqlQueryResultBase<QString>(),
    CO2_equivalent(CO2_equivalent),
    enabled_only(enabled_only),
    m_scope(scope),
    m_adjusted_kg(inspectionChargeFactor(circuit_attributes.value("refrigerant").toString()) > 0)
{
    QStringList query_where;
    if (scope > 0) query_where << QString("scope = %1").arg(scope);
    if (enabled_only) query_where << "enabled = 1";
    if (exec(QString("SELECT uuid, enabled, name, description, delay FROM warnings%1").arg(query_where.count() ? (" WHERE " + query_where.join(" AND ")) : ""))
        && !circuit_attributes.isEmpty()) {
        const QString refrigerant = circuit_attributes.value("refrigerant").toString();
        const double amount = circuit_attributes.value("refrigerant_amount").toDouble();
        const double GWP = refrigerantGWP(refrigerant);
        circuit_attributes.insert("gwp", GWP);
        circuit_attributes.insert("co2_equivalent", GWP * amount / 1000.0);

        const int manual_interval = circuit_attributes.value("inspection_interval").toInt();
        int automatic_interval = 0;
        if (m_adjusted_kg) {
            automatic_interval = circuitInspectionInterval(refrigerant, amount, CO2_equivalent,
                                                           circuit_attributes.value("hermetic").toInt(),
                                                           circuit_attributes.value("leak_detector").toInt());
        }

        for (int i = 0; i < result()->count(); ++i) {
            QString id = result()->at(i).value("uuid").toString();
            if (isInspectionIntervalWarning(id)) {
                const int delay = result()->at(i).value("delay").toInt();
                if (m_adjusted_kg) {
                    // Match the enabled reminder by interval, bypassing its CO2 conditions.
                    // A manual schedule below the threshold uses the annual reminder setting.
                    const int reminder = automatic_interval ? automatic_interval : 365;
                    if (delay != reminder || (!automatic_interval && !manual_interval)) {
                        result()->removeAt(i--);
                    } else {
                        (*result())[i].insert("delay", effectiveInspectionInterval(automatic_interval, manual_interval));
                    }
                    continue;
                }
                (*result())[i].insert("delay", effectiveInspectionInterval(delay, manual_interval));
            }
            bool skip = false;
            WarningFilters warning_filters(id, CO2_equivalent);
            while (warning_filters.next()) {
                QString circuit_attribute = circuit_attributes.value(warning_filters.value("circuit_attribute").toString()).toString();
                QString function = warning_filters.value("function").toString();
                QString value = warning_filters.value("value").toString();
                bool ok1 = true, ok2 = true;
                double f_circuit_attribute = circuit_attribute.toDouble(&ok1);
                double f_value = value.toDouble(&ok2);
                if (ok1 && ok2) {
                    if (function == "=" && f_circuit_attribute == f_value) {}
                    else if (function == "!=" && f_circuit_attribute != f_value) {}
                    else if (function == ">" && f_circuit_attribute > f_value) {}
                    else if (function == ">=" && f_circuit_attribute >= f_value) {}
                    else if (function == "<" && f_circuit_attribute < f_value) {}
                    else if (function == "<=" && f_circuit_attribute <= f_value) {}
                    else { skip = true; break; }
                } else {
                    if (function == "=" && circuit_attribute == value) {}
                    else if (function == "!=" && circuit_attribute != value) {}
                    else if (function == ">" && circuit_attribute > value) {}
                    else if (function == ">=" && circuit_attribute >= value) {}
                    else if (function == "<" && circuit_attribute < value) {}
                    else if (function == "<=" && circuit_attribute <= value) {}
                    else { skip = true; break; }
                }
            }
            if (skip) { result()->removeAt(i); i--; continue; }
            WarningConditions warning_conditions(id, CO2_equivalent);
            while (warning_conditions.next()) {
                conditions_value_ins[id] << Expression(warning_conditions.value("value_ins").toString());
                conditions_value_nom[id] << Expression(warning_conditions.value("value_nom").toString());
                conditions_functions[id] << warning_conditions.value("function").toString();
            }
        }
    }
}

QString Warnings::tr(const char *s) { return QApplication::translate("Warnings", s); }

int Warnings::warningConditionValueInsCount(const QString &uuid) { return conditions_value_ins.value(uuid).count(); }

Expression Warnings::warningConditionValueIns(const QString &uuid, int i) { return conditions_value_ins.value(uuid).at(i); }

int Warnings::warningConditionValueNomCount(const QString &uuid) { return conditions_value_nom.value(uuid).count(); }

Expression Warnings::warningConditionValueNom(const QString &uuid, int i) { return conditions_value_nom.value(uuid).at(i); }

int Warnings::warningConditionFunctionCount(const QString &uuid) { return conditions_functions.value(uuid).count(); }

QString Warnings::warningConditionFunction(const QString &uuid, int i) { return conditions_functions.value(uuid).at(i); }

void Warnings::saveResult()
{
    int n = query()->record().count();
    *pos() = -1;
    result()->clear();
    initWarnings(result(), 0, QString(), CO2_equivalent, enabled_only, m_scope, m_adjusted_kg);
    QVariantMap row;
    while (query()->next()) {
        if (isPredefined(query()->value(0).toString()))
            continue;
        row.clear();
        for (int i = 0; i < n; ++i) {
            row.insert(query()->record().fieldName(i), query()->value(i));
        }
        *result() << row;
    }
}

void Warnings::initWarnings(ListOfVariantMaps *map, int type, const QString &id, bool CO2_equivalent, bool enabled_only, int scope, bool adjusted_kg)
{
    QString w;
    if (scope == 0 || (scope & Variable::Inspection)) {
        w = predefinedUUID(1000);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Refrigerant leakage above limit"),
                            CO2_equivalent ? tr("5 - 50 t of CO\342\202\202 equivalent, before 2011")
                                           : tr("3 - 10 kg, before 2011"),
                            0, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "commissioning", "<", "2011.07.04");
                if (CO2_equivalent) {
                    initFilter(map, w, "co2_equivalent", ">=", "5");
                    initFilter(map, w, "co2_equivalent", "<", "50");
                } else {
                    initFilter(map, w, "refrigerant_amount", ">=", "3");
                    initFilter(map, w, "refrigerant_amount", "<", "10");
                }
            } else if (type == 2) {
                initCondition(map, w, "nominal", "=", "0");
                initCondition(map, w, "100*(refr_add_am-refr_reco)/refrigerant_amount", ">", "8");
            }
        }
        w = predefinedUUID(1001);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Refrigerant leakage above limit"),
                            CO2_equivalent ? tr("5 - 50 t of CO\342\202\202 equivalent, after 2011")
                                           : tr("3 - 10 kg, after 2011"),
                            0, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "commissioning", ">=", "2011.07.04");
                if (CO2_equivalent) {
                    initFilter(map, w, "co2_equivalent", ">=", "5");
                    initFilter(map, w, "co2_equivalent", "<", "50");
                } else {
                    initFilter(map, w, "refrigerant_amount", ">=", "3");
                    initFilter(map, w, "refrigerant_amount", "<", "10");
                }
            } else if (type == 2) {
                initCondition(map, w, "nominal", "=", "0");
                initCondition(map, w, "100*(refr_add_am-refr_reco)/refrigerant_amount", ">", "6");
            }
        }
        w = predefinedUUID(1002);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Refrigerant leakage above limit"),
                            CO2_equivalent ? tr("50 - 500 t of CO\342\202\202 equivalent, before 2011")
                                           : tr("10 - 100 kg, before 2011"),
                            0, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "commissioning", "<", "2011.07.04");
                if (CO2_equivalent) {
                    initFilter(map, w, "co2_equivalent", ">=", "50");
                    initFilter(map, w, "co2_equivalent", "<", "500");
                } else {
                    initFilter(map, w, "refrigerant_amount", ">=", "10");
                    initFilter(map, w, "refrigerant_amount", "<", "100");
                }
            } else if (type == 2) {
                initCondition(map, w, "nominal", "=", "0");
                initCondition(map, w, "100*(refr_add_am-refr_reco)/refrigerant_amount", ">", "6");
            }
        }
        w = predefinedUUID(1003);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Refrigerant leakage above limit"),
                            CO2_equivalent ? tr("50 - 500 t of CO\342\202\202 equivalent, after 2011")
                                           : tr("10 - 100 kg, after 2011"),
                            0, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "commissioning", ">=", "2011.07.04");
                if (CO2_equivalent) {
                    initFilter(map, w, "co2_equivalent", ">=", "50");
                    initFilter(map, w, "co2_equivalent", "<", "500");
                } else {
                    initFilter(map, w, "refrigerant_amount", ">=", "10");
                    initFilter(map, w, "refrigerant_amount", "<", "100");
                }
            } else if (type == 2) {
                initCondition(map, w, "nominal", "=", "0");
                initCondition(map, w, "100*(refr_add_am-refr_reco)/refrigerant_amount", ">", "4");
            }
        }
        w = predefinedUUID(1004);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Refrigerant leakage above limit"),
                            CO2_equivalent ? tr("above 500 t of CO\342\202\202 equivalent, before 2011")
                                           : tr("above 100 kg, before 2011"),
                            0, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "commissioning", "<", "2011.07.04");
                if (CO2_equivalent) {
                    initFilter(map, w, "co2_equivalent", ">=", "500");
                } else {
                    initFilter(map, w, "refrigerant_amount", ">=", "100");
                }
            } else if (type == 2) {
                initCondition(map, w, "nominal", "=", "0");
                initCondition(map, w, "100*(refr_add_am-refr_reco)/refrigerant_amount", ">", "4");
            }
        }
        w = predefinedUUID(1005);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Refrigerant leakage above limit"),
                            CO2_equivalent ? tr("above 500 t of CO\342\202\202 equivalent, after 2011")
                                           : tr("above 100 kg, after 2011"),
                            0, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "commissioning", ">=", "2011.07.04");
                if (CO2_equivalent) {
                    initFilter(map, w, "co2_equivalent", ">=", "500");
                } else {
                    initFilter(map, w, "refrigerant_amount", ">=", "100");
                }
            } else if (type == 2) {
                initCondition(map, w, "nominal", "=", "0");
                initCondition(map, w, "100*(refr_add_am-refr_reco)/refrigerant_amount", ">", "2");
            }
        }
        w = predefinedUUID(1100);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Refrigerant leakage"), "", 0, enabled_only);
            } else if (type == 2) {
                initCondition(map, w, "p_to_t_vap(p_0)", "<", "p_to_t_vap(p_0)");
                initCondition(map, w, "t_evap_out-p_to_t_vap(p_0)", ">", "t_evap_out-p_to_t_vap(p_0)");
                initCondition(map, w, "p_to_t(p_c)", "<", "p_to_t(p_c)");
                initCondition(map, w, "p_to_t(p_c)-t_ev", "<", "p_to_t(p_c)-t_ev");
                initCondition(map, w, "t_comp_out", ">", "t_comp_out");
                initCondition(map, w, "abs(t_sec_cond_in-p_to_t(p_c))", "<", "abs(t_sec_cond_in-p_to_t(p_c))");
                initCondition(map, w, "abs(t_sec_evap_in-p_to_t_vap(p_0))", "<", "abs(t_sec_evap_in-p_to_t_vap(p_0))");
            }
        }
        w = predefinedUUID(1101);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Compressor valve leakage"), "", 0, enabled_only);
            } else if (type == 2) {
                initCondition(map, w, "p_to_t_vap(p_0)", ">", "p_to_t_vap(p_0)");
                initCondition(map, w, "t_evap_out-p_to_t_vap(p_0)", "<", "t_evap_out-p_to_t_vap(p_0)");
                initCondition(map, w, "p_to_t(p_c)", "<", "p_to_t(p_c)");
                initCondition(map, w, "p_to_t(p_c)-t_ev", "<", "p_to_t(p_c)-t_ev");
                initCondition(map, w, "t_comp_out", ">", "t_comp_out");
                initCondition(map, w, "abs(t_sec_cond_in-p_to_t(p_c))", "<", "abs(t_sec_cond_in-p_to_t(p_c))");
                initCondition(map, w, "abs(t_sec_evap_in-p_to_t_vap(p_0))", "<", "abs(t_sec_evap_in-p_to_t_vap(p_0))");
            }
        }
        w = predefinedUUID(1102);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Liquid-line restriction"), "", 0, enabled_only);
            } else if (type == 2) {
                initCondition(map, w, "p_to_t_vap(p_0)", "<", "p_to_t_vap(p_0)");
                initCondition(map, w, "t_evap_out-p_to_t_vap(p_0)", ">", "t_evap_out-p_to_t_vap(p_0)");
                initCondition(map, w, "p_to_t(p_c)", "<", "p_to_t(p_c)");
                initCondition(map, w, "p_to_t(p_c)-t_ev", ">", "p_to_t(p_c)-t_ev");
                initCondition(map, w, "t_comp_out", ">", "t_comp_out");
                initCondition(map, w, "abs(t_sec_cond_in-p_to_t(p_c))", "<", "abs(t_sec_cond_in-p_to_t(p_c))");
                initCondition(map, w, "abs(t_sec_evap_in-p_to_t_vap(p_0))", "<", "abs(t_sec_evap_in-p_to_t_vap(p_0))");
            }
        }
        w = predefinedUUID(1103);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Condenser fouling"), "", 0, enabled_only);
            } else if (type == 2) {
                initCondition(map, w, "p_to_t_vap(p_0)", ">", "p_to_t_vap(p_0)");
                initCondition(map, w, "t_evap_out-p_to_t_vap(p_0)", "<", "t_evap_out-p_to_t_vap(p_0)");
                initCondition(map, w, "p_to_t(p_c)", ">", "p_to_t(p_c)");
                initCondition(map, w, "p_to_t(p_c)-t_ev", "<", "p_to_t(p_c)-t_ev");
                initCondition(map, w, "t_comp_out", ">", "t_comp_out");
                initCondition(map, w, "abs(t_sec_cond_in-p_to_t(p_c))", ">", "abs(t_sec_cond_in-p_to_t(p_c))");
                initCondition(map, w, "abs(t_sec_evap_in-p_to_t_vap(p_0))", "<", "abs(t_sec_evap_in-p_to_t_vap(p_0))");
            }
        }
        w = predefinedUUID(1104);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Evaporator fouling"), "", 0, enabled_only);
            } else if (type == 2) {
                initCondition(map, w, "p_to_t_vap(p_0)", "<", "p_to_t_vap(p_0)");
                initCondition(map, w, "t_evap_out-p_to_t_vap(p_0)", "<", "t_evap_out-p_to_t_vap(p_0)");
                initCondition(map, w, "p_to_t(p_c)", "<", "p_to_t(p_c)");
                initCondition(map, w, "p_to_t(p_c)-t_ev", "<", "p_to_t(p_c)-t_ev");
                initCondition(map, w, "t_comp_out", "<", "t_comp_out");
                initCondition(map, w, "abs(t_sec_cond_in-p_to_t(p_c))", "<", "abs(t_sec_cond_in-p_to_t(p_c))");
                initCondition(map, w, "abs(t_sec_evap_in-p_to_t_vap(p_0))", ">", "abs(t_sec_evap_in-p_to_t_vap(p_0))");
            }
        }

        if (CO2_equivalent || adjusted_kg) {
            w = predefinedUUID(1210);
            if (id.isEmpty() || id == w) {
                if (type == 0) {
                    initWarning(map, w, tr("Needs inspection"), tr("once in 2 years"), 730, enabled_only);
                } else if (type == 1) {
                    initFilter(map, w, "leak_detector", "=", "1");
                } else if (type == 2) {
                    initCondition(map, w, "co2_equivalent", ">=", "if(hermetic,10,5)");
                    initCondition(map, w, "co2_equivalent", "<", "50");
                }
            }
            w = predefinedUUID(1211);
            if (id.isEmpty() || id == w) {
                if (type == 0) {
                    initWarning(map, w, tr("Needs inspection"), tr("once a year"), 365, enabled_only);
                } else if (type == 2) {
                    initCondition(map, w, "co2_equivalent", ">=", "if(leak_detector,50,if(hermetic,10,5))");
                    initCondition(map, w, "co2_equivalent", "<", "if(leak_detector,500,50)");
                }
            }
            w = predefinedUUID(1212);
            if (id.isEmpty() || id == w) {
                if (type == 0) {
                    initWarning(map, w, tr("Needs inspection"), tr("once in 6 months"), 182, enabled_only);
                } else if (type == 2) {
                    initCondition(map, w, "co2_equivalent", ">=", "if(leak_detector,500,50)");
                    initCondition(map, w, "if(leak_detector,0,co2_equivalent)", "<", "if(leak_detector,1,500)");
                }
            }
            w = predefinedUUID(1213);
            if (id.isEmpty() || id == w) {
                if (type == 0) {
                    initWarning(map, w, tr("Needs inspection"), tr("once in 3 months"), 91, enabled_only);
                } else if (type == 1) {
                    initFilter(map, w, "leak_detector", "=", "0");
                } else if (type == 2) {
                    initCondition(map, w, "co2_equivalent", ">=", "500");
                }
            }
            return;
        }

        // Pre-CO2 equivalent

        w = predefinedUUID(1200);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Needs inspection"), tr("3 - 30 kg"), 365, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "hermetic", "=", "0");
                initFilter(map, w, "refrigerant_amount", ">=", "3");
                initFilter(map, w, "refrigerant_amount", "<", "30");
            }
        }
        w = predefinedUUID(1202);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Needs inspection"), tr("6 - 30 kg, hermetically sealed"), 365, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "hermetic", "=", "1");
                initFilter(map, w, "refrigerant_amount", ">=", "6");
                initFilter(map, w, "refrigerant_amount", "<", "30");
            }
        }
        w = predefinedUUID(1204);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Needs inspection"), tr("30 - 300 kg"), 182, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "leak_detector", "=", "0");
                initFilter(map, w, "refrigerant_amount", ">=", "30");
                initFilter(map, w, "refrigerant_amount", "<", "300");
            }
        }
        w = predefinedUUID(1205);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Needs inspection"), tr("30 - 300 kg, leakage detector installed"), 365, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "leak_detector", "=", "1");
                initFilter(map, w, "refrigerant_amount", ">=", "30");
                initFilter(map, w, "refrigerant_amount", "<", "300");
            }
        }
        w = predefinedUUID(1206);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Needs inspection"), tr("above 300 kg"), 91, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "leak_detector", "=", "0");
                initFilter(map, w, "refrigerant_amount", ">=", "300");
            }
        }
        w = predefinedUUID(1207);
        if (id.isEmpty() || id == w) {
            if (type == 0) {
                initWarning(map, w, tr("Needs inspection"), tr("above 300 kg, leakage detector installed"), 182, enabled_only);
            } else if (type == 1) {
                initFilter(map, w, "leak_detector", "=", "1");
                initFilter(map, w, "refrigerant_amount", ">=", "300");
            }
        }
    }
}

static int inspectionIntervalForCharge(double amount, double minimum, double semiannual, double quarterly, bool leak_detector)
{
    if (amount >= quarterly)
        return leak_detector ? 182 : 91;
    if (amount >= semiannual)
        return leak_detector ? 365 : 182;
    if (amount >= minimum)
        return leak_detector ? 730 : 365;
    return 0;
}

int Warnings::circuitInspectionInterval(const QString &refrigerant, double refrigerant_amount, bool CO2_equivalent, bool hermetic, bool leak_detector, int interval)
{
    int result = 0;
    const double factor = inspectionChargeFactor(refrigerant);
    if (factor > 0) {
        result = inspectionIntervalForCharge(refrigerant_amount * factor, hermetic ? 2.0 : 1.0, 10.0, 100.0, leak_detector);
    } else if (CO2_equivalent) {
        result = inspectionIntervalForCharge(refrigerant_amount * refrigerantGWP(refrigerant),
                                             minimumInspectionCO2EquivalentKg(hermetic), 50000.0, 500000.0, leak_detector);
    } else {
        if (refrigerant_amount >= 300.0) {
            result = leak_detector ? 182 : 91;
        } else if (refrigerant_amount >= 30.0) {
            result = leak_detector ? 365 : 182;
        } else if (refrigerant_amount >= (hermetic ? 6.0 : 3.0)) {
            result = 365;
        }
    }
    return effectiveInspectionInterval(result, interval);
}

void Warnings::initWarning(ListOfVariantMaps *map, const QString &uuid, const QString &name, const QString &description, int delay, bool enabled_only)
{
    MTSqlQuery query;
    query.prepare("SELECT enabled FROM warnings WHERE uuid = :uuid");
    query.bindValue(":uuid", uuid);
    query.exec();
    QVariantMap set;
    if (query.next()) {
        if (enabled_only && !query.value(0).toInt()) { return; }
        set.insert("enabled", query.value(0).toInt());
    } else {
        set.insert("enabled", 1);
    }
    set.insert("uuid", uuid);
    set.insert("name", name);
    set.insert("description", description);
    set.insert("delay", delay);
    *map << set;
}

void Warnings::initFilter(ListOfVariantMaps *map, const QString &warning_uuid, const QString &circuit_attribute, const QString &function, const QString &value)
{
    QVariantMap set;
    set.insert("warning_uuid", warning_uuid);
    set.insert("circuit_attribute", circuit_attribute);
    set.insert("function", function);
    set.insert("value", value);
    *map << set;
}

void Warnings::initCondition(ListOfVariantMaps *map, const QString &warning_uuid, const QString &value_ins, const QString &function, const QString &value_nom)
{
    QVariantMap set;
    set.insert("warning_uuid", warning_uuid);
    set.insert("value_ins", value_ins);
    set.insert("function", function);
    set.insert("value_nom", value_nom);
    *map << set;
}

Warning::Warning(const QString &uuid, bool CO2_equivalent):
    MTSqlQueryResultBase<QString>(),
    uuid(uuid),
    CO2_equivalent(CO2_equivalent)
{
    prepare("SELECT * FROM warnings WHERE uuid = :uuid");
    bindValue(":uuid", uuid);
    exec();
}

void Warning::saveResult()
{
    int n = query()->record().count();
    *pos() = -1;
    result()->clear();
    Warnings::initWarnings(result(), 0, uuid, CO2_equivalent);
    if (Warnings::isPredefined(uuid))
        return;
    QVariantMap row;
    while (query()->next()) {
        row.clear();
        for (int i = 0; i < n; ++i) {
            row.insert(query()->record().fieldName(i), query()->value(i));
        }
        *result() << row;
    }
}

WarningFilters::WarningFilters(const QString &warning_uuid, bool CO2_equivalent):
    MTSqlQueryResultBase<QString>(),
    warning_uuid(warning_uuid),
    CO2_equivalent(CO2_equivalent)
{
    prepare("SELECT * FROM warnings_filters WHERE warning_uuid = :warning_uuid");
    bindValue(":warning_uuid", warning_uuid);
    exec();
}

void WarningFilters::saveResult()
{
    int n = query()->record().count();
    *pos() = -1;
    result()->clear();
    Warnings::initWarnings(result(), 1, warning_uuid, CO2_equivalent);
    if (Warnings::isPredefined(warning_uuid))
        return;
    QVariantMap row;
    while (query()->next()) {
        row.clear();
        for (int i = 0; i < n; ++i) {
            row.insert(query()->record().fieldName(i), query()->value(i));
        }
        *result() << row;
    }
}

WarningConditions::WarningConditions(const QString &warning_uuid, bool CO2_equivalent):
    MTSqlQueryResultBase<QString>(),
    warning_uuid(warning_uuid),
    CO2_equivalent(CO2_equivalent)
{
    prepare("SELECT * FROM warnings_conditions WHERE warning_uuid = :warning_uuid");
    bindValue(":warning_uuid", warning_uuid);
    exec();
}

void WarningConditions::saveResult()
{
    int n = query()->record().count();
    *pos() = -1;
    result()->clear();
    Warnings::initWarnings(result(), 2, warning_uuid, CO2_equivalent);
    if (Warnings::isPredefined(warning_uuid))
        return;
    QVariantMap row;
    while (query()->next()) {
        row.clear();
        for (int i = 0; i < n; ++i) {
            row.insert(query()->record().fieldName(i), query()->value(i));
        }
        *result() << row;
    }
}
