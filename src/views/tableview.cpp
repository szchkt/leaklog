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

#include "tableview.h"

#include "global.h"
#include "expression.h"
#include "mttextstream.h"
#include "records.h"
#include "viewtabsettings.h"
#include "mainwindowsettings.h"
#include "toolbarstack.h"
#include "htmlbuilder.h"
#include "variableevaluation.h"
#include "variables.h"
#include "warnings.h"
#include "mtaddress.h"

using namespace Global;

TableView::TableView(ViewTabSettings *settings):
    InspectionDetailsView(settings)
{
}

QString TableView::renderHTML(bool)
{
    QString customer_uuid = settings->selectedCustomerUUID();
    QString circuit_uuid = settings->toolBarStack()->isTableForAllCircuitsChecked() ? QString() : settings->selectedCircuitUUID();
    QString table_uuid = settings->currentTableUUID();
    int year = settings->toolBarStack()->filterSinceValue();
    bool CO2_equivalent = settings->toolBarStack()->isCO2EquivalentChecked();
    QString compressor_uuid = settings->selectedCompressorUUID();

    QString html; MTTextStream out(&html);

    writeServiceCompany(out);

    Customer customer(customer_uuid);

    MTQuery circuits_query = customer.circuits();
    if (!circuit_uuid.isEmpty()) {
        circuits_query.parents().insert("uuid", circuit_uuid);
    } else {
        if (settings->toolBarStack()->starredOnly()) {
            circuits_query.addFilter("starred <> ?", "0");
        }
    }
    if (settings->toolBarStack()->isTableForAllCircuitsExceptDecommissionedChecked()) {
        circuits_query.setPredicate(QString("(COALESCE(disused, 0) = %1 OR decommissioning >= '%2')").arg(Circuit::Commissioned).arg(settings->toolBarStack()->minimumDecommissioningDateForTableOfAllCircuits().toString(DATE_FORMAT)));
    }
    ListOfVariantMaps circuits = circuits_query.listAll("*, " + circuitRefrigerantAmountQuery());

    Table table(table_uuid);
    const QString stamp = writeServiceCompanyOrInspectorStamp();

    int c = 0;
    foreach (const QVariantMap &circuit, circuits) {
        c++;
        circuit_uuid = circuit.value("uuid").toString();
        QString circuit_id = circuit.value("id").toString();

        VariableEvaluation::EvaluationContext var_evaluation(customer_uuid, circuit_uuid);

        ListOfVariantMaps inspections(Inspection::query({{"circuit_uuid", circuit_uuid}}).listAll("*", "date ASC"));
        QString last_inspection_uuid, last_entry_uuid;
        for (int i = 0; i < inspections.count(); ++i) {
            QString uuid = inspections.at(i).value("uuid").toString();
            last_entry_uuid = uuid;
            if (inspections.at(i).value("inspection_type").toInt() != Inspection::Repair) {
                last_inspection_uuid = uuid;
            }
            QString date = inspections.at(i).value("date").toString();
            if ((!table.highlightNominal() || inspections.at(i).value("inspection_type").toInt() != Inspection::NominalInspection)
                && date.split(".").first().toInt() < year) {
                inspections.removeAt(i);
                i--;
            }
        }

        QString title = circuit.value("name").toString();
        if (title.simplified().isEmpty())
            title = circuit.value("device").toString();
        if (title.simplified().isEmpty())
            title = QString("%1 %2").arg(circuit.value("manufacturer").toString()).arg(circuit.value("type").toString());
        if (title.simplified().isEmpty())
            title = tr("Table of Inspections", "View Title");
        else
            title = tr("Table of Inspections: %1", "View Title").arg(title);
        out << "<table cellspacing=\"0\" cellpadding=\"4\" style=\"width:100%;\"><tr><th style=\"font-size: medium;\">";
        out << escapeString(title) << "</th></tr></table><br>";

        out << QString("<div%1><table cellspacing=\"0\">").arg(c > 1 ? " class=\"print_only\"" : "");
        out << "<tr><th>" << QApplication::translate("Customer", "ID");
        out << "</th><th>" << QApplication::translate("Customer", "Company");
        out << "</th><th>" << QApplication::translate("Customer", "Address");
        out << "</th><th>" << QApplication::translate("Customer", "E-mail");
        out << "</th><th>" << QApplication::translate("Customer", "Phone");
        out << "</th></tr><tr>";
        out << "<td>" << toolTipLink("customer", customer.value("id").toString(), customer_uuid) << "</td>";
        out << "<td>" << MTVariant(customer.value("company")) << "</td>";
        out << "<td>" << MTAddress(customer.value("address").toString()).toHtml() << "</td>";
        out << "<td>" << MTVariant(customer.value("mail")) << "</td>";
        out << "<td>" << MTVariant(customer.value("phone")) << "</td>";
        out << "</tr></table><br /></div>";

        writeCircuitsTable(out, customer_uuid, circuit_uuid, 8, false);

        // *** Table ***
        if (table.value("scope").toInt() & Variable::Compressor) {
            HTMLTable *compressors_table = new HTMLTable("cellspacing=\"0\"");
            HTMLTableRow *compressors_table_row = compressors_table->addRow();

            HTMLTableCell *cell;
            if (compressor_uuid.isEmpty())
                cell = compressors_table_row->addHeaderCell();
            else
                cell = compressors_table_row->addCell("style=\"text-align: center;\"");
            *(cell->link("customer:" + customer_uuid + "/circuit:" + circuit_uuid + "/compressor:/table"))
                    << tr("All compressors");

            ListOfVariantMaps compressors = Compressor::query({{"circuit_uuid", circuit_uuid}}).listAll();
            for (int i = 0; i < compressors.count(); ++i) {
                if (compressor_uuid == compressors.at(i).value("uuid").toString())
                    cell = compressors_table_row->addHeaderCell();
                else
                    cell = compressors_table_row->addCell("style=\"text-align: center;\"");
                *(cell->link("customer:" + customer_uuid + "/circuit:" + circuit_uuid
                             + "/compressor:" + compressors.at(i).value("uuid").toString() + "/table"))
                        << compressors.at(i).value("name").toString();
            }
            out << "<br>" << compressors_table->html();

            QStringList compressor_uuids;
            if (compressor_uuid.isEmpty()) {
                for (int i = 0; i < compressors.count(); ++i) {
                    compressor_uuids.append(compressors.at(i).value("uuid").toString());
                }
            } else {
                compressor_uuids.append(compressor_uuid);
            }
            for (int i = 0; i < compressor_uuids.count(); ++i) {
                MTQuery inspections_compressors_query = InspectionCompressor::query({{"circuit_uuid", circuit_uuid}, {"compressor_uuid", compressor_uuids.at(i)}});
                inspections_compressors_query.setTable("inspections_compressors JOIN inspections ON inspections.uuid = inspections_compressors.inspection_uuid");
                if (table.value("highlight_nominal").toInt())
                    inspections_compressors_query.setPredicate("(inspections.date > '" + QString::number(year) + "' OR inspection_type = 1)");
                else
                    inspections_compressors_query.setPredicate("inspections.date > '" + QString::number(year) + "'");

                ListOfVariantMaps inspections_compressors = inspections_compressors_query.listAll("inspections_compressors.*, inspections.date, inspections.inspection_type", "inspections.date ASC");

                if (compressor_uuids.count() > 1) {
                    for (int n = 0; n < compressors.count(); ++n) {
                        if (compressor_uuids.at(i) == compressors.at(n).value("uuid").toString()) {
                            out << "<h4><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid
                                << "/compressor:" << compressors.at(i).value("uuid").toString() << "/table\">"
                                << compressors.at(n).value("name").toString() << "</a></h4>";
                            break;
                        }
                    }
                } else {
                    out << "<br>";
                }

                var_evaluation.setNominalInspection(QVariantMap());
                out << writeInspectionsTable(circuit, table, inspections_compressors, var_evaluation)->html();
            }
        } else {
            out << "<br>" << writeInspectionsTable(circuit, table, inspections, var_evaluation)->html();
        }

        //*** Warnings ***
        if (!(table.value("scope").toInt() & Variable::Compressor) || !compressor_uuid.isEmpty()) {
            Warnings warnings(CO2_equivalent, true, circuit, table.value("scope").toInt());
            QString warnings_html;
            QStringList last_warnings_list, backup_warnings;
            for (int i = 0; i < inspections.count(); ++i) {
                QString inspection_date = inspections.at(i).value("date").toString();
                QStringList warnings_list = listWarnings(warnings, circuit, var_evaluation.nominalInspection(), inspections[i]);
                backup_warnings = warnings_list;
                for (int n = 0; n < warnings_list.count(); ++n) {
                    if (last_warnings_list.contains(warnings_list.at(n))) {
                        warnings_list[n].prepend("<span style=\"color: red;\"><b>");
                        warnings_list[n].append("</b></span>");
                    }
                }
                if (warnings_list.count()) {
                    warnings_html.append("<tr><td><a href=\"customer:" + customer_uuid + "/circuit:" + circuit_uuid);
                    warnings_html.append(inspections.at(i).value("inspection_type").toInt() == Inspection::Repair ? "/repair:" : "/inspection:");
                    warnings_html.append(inspections.at(i).value("uuid").toString() + "\">");
                    warnings_html.append(settings->mainWindowSettings().formatDateTime(inspection_date) + "</a>");
                    warnings_html.append("</td><td>");
                    warnings_html.append(warnings_list.join(", "));
                    warnings_html.append("</td></tr>");
                }
                if (!inspections.at(i).value("outside_interval").toInt())
                    last_warnings_list.clear();
                last_warnings_list << backup_warnings;
            }
            QStringList delayed_warnings = listDelayedWarnings(warnings, circuit, var_evaluation.nominalInspection(),
                                                               last_entry_uuid, last_inspection_uuid);
            if (delayed_warnings.count()) {
                warnings_html.append("<tr><td colspan=\"2\"><b>");
                warnings_html.append(delayed_warnings.join(", "));
                warnings_html.append("</b></td></tr>");
            }
            if (!warnings_html.isEmpty()) {
                out << "<br /><table cellspacing=\"0\">";
                out << "<tr><th width=\"20%\">" << tr("Date") << "</th><th>" << tr("Warnings") << "</th></tr>";
                out << warnings_html;
                out << "</table>";
            }
        }
        out << stamp;
        if (c < circuits.count())
            out << "<div style=\"page-break-after: always;\"><br /></div>";
    }

    QString colours = !settings->isPrinterFriendlyVersionChecked() ? "<link href=\"colours.css\" rel=\"stylesheet\" type=\"text/css\" />" : "";
    return viewTemplate("table").arg(colours).arg(html);
}

HTMLTable *TableView::writeInspectionsTable(const QVariantMap &circuit, Table &table_record,
                                            ListOfVariantMaps &inspections, VariableEvaluation::EvaluationContext &var_evaluation)
{
    QStringList table_vars = table_record.variables();
    VariableEvaluation::Variable *variable = NULL, *subvariable = NULL;
    HTMLTable *table = new HTMLTable("cellspacing=\"0\"");
    HTMLTableRow *row = table->addRow();
    row->addClass("border_top");
    HTMLTableCell *cell = NULL;
    HTMLParentElement *el = NULL;

//*** Head ***
    HTMLTableHead *thead = table->thead();
    thead->addClass("sticky");
    row = thead->addRow();
    row->addClass("border_top");
    *(row->addHeaderCell("rowspan=\"3\"")) << tr("Date");
    for (int i = 0; i < table_vars.count(); ++i) {
        variable = var_evaluation.variable(table_vars.at(i));
        if (!variable) continue;
        int subvar_count = variable->countSubvariables();
        int rowspan = 1;
        if (subvar_count > 0) rowspan = 1;
        else if (variable->unit() != "") rowspan =  2;
        else rowspan = 3;
        *(row->addHeaderCell(QString("colspan=\"%1\" rowspan=\"%2\" class=\"%3\"")
                           .arg(subvar_count)
                           .arg(rowspan)
                           .arg(variable->colBg()))) << variable->name();
    }
    row = thead->addRow();
    for (int i = 0; i < table_vars.count(); ++i) {
        variable = var_evaluation.variable(table_vars.at(i));
        if (!variable) continue;
        if (variable->countSubvariables() > 0) {
            QList<VariableEvaluation::Variable *> subvariables = variable->subvariables();
            for (int n = 0; n < subvariables.count(); ++n) {
                subvariable = subvariables.at(n);
                *(row->addHeaderCell(QString("rowspan=\"%1\" class=\"%2\"")
                                   .arg(subvariable->unit().isEmpty() ? 2 : 1)
                                   .arg(variable->colBg())))
                        << subvariable->name();
            }
        }
    }
    row = thead->addRow();
    row->addClass("border_bottom");
    int column_count = 1 + table_vars.count();
    for (int i = 0; i < table_vars.count(); ++i) {
        variable = var_evaluation.variable(table_vars.at(i));
        if (!variable) continue;
        if (variable->countSubvariables() > 0) {
            QList<VariableEvaluation::Variable *> subvariables = variable->subvariables();
            column_count += subvariables.count();
            QString unit;
            for (int n = 0; n < subvariables.count(); ++n) {
                unit = subvariables.at(n)->unit();
                if (!unit.isEmpty()) {
                    *(row->addHeaderCell(QString("class=\"%1\"").arg(variable->colBg())))
                            << unit;
                }
            }
        } else {
            if (!variable->unit().isEmpty()) {
                *(row->addHeaderCell(QString("class=\"%1\"").arg(variable->colBg())))
                        << variable->unit();
            }
        }
    }

//*** Body ***
    HTMLTableBody *tbody = table->tbody();
    for (int i = 0; i < inspections.count(); ++i) {
        bool is_outside_interval = inspections.at(i).value("outside_interval").toInt();
        QString inspection_date = inspections.at(i).value("date").toString();
        QString customer_uuid = circuit.value("customer_uuid").toString();
        QString circuit_uuid = circuit.value("uuid").toString();
        QString inspection_uuid = inspections.at(i).value("uuid").toString();
        Inspection::Type inspection_type = (Inspection::Type)inspections.at(i).value("inspection_type").toInt();

        if (Inspection::showDescriptionForInspectionType(inspection_type)) {
            QString description = Inspection::descriptionForInspectionType(inspection_type, inspections.at(i).value("inspection_type_data").toString());

            if (!description.isEmpty()) {
                row = tbody->addRow();
                *row->addCell() << toolTipLink("customer/circuit/inspection",
                                               settings->mainWindowSettings().formatDateTime(inspection_date),
                                               customer_uuid, circuit_uuid, inspection_uuid, ToolTipLinkItemRemove);
                *row->addCell(QString("colspan=\"%1\"").arg(column_count)) << escapeString(description);
                continue;
            }
        }

        if (inspection_type == Inspection::NominalInspection)
            var_evaluation.setNominalInspection(inspections.at(i));

        row = tbody->addRow();
        if (inspection_type == Inspection::NominalInspection && table_record.highlightNominal()) {
            row->addClass("nominal");
        }
        el = cell = row->addCell();
        switch (inspection_type) {
            case Inspection::NominalInspection:
                el = cell->bold();
                break;
            case Inspection::Repair:
                el = cell->italics();
                break;
            default:
                break;
        }
        *el << toolTipLink(inspection_type == Inspection::Repair ? "customer/circuit/repair" : "customer/circuit/inspection",
                           settings->mainWindowSettings().formatDateTime(inspection_date),
                           customer_uuid, circuit_uuid, inspection_uuid);
        if (is_outside_interval) { *el << "*"; }

        for (int n = 0; n < table_vars.count(); ++n) {
            variable = var_evaluation.variable(table_vars.at(n));
            if (!variable) continue;
            bool compare_nom = false; int rowspan = 1; QString ins_value; QString nom_value;
            QList<VariableEvaluation::Variable *> subvariables = variable->subvariables();
            if (subvariables.count() > 0) {
                for (int s = 0; s < subvariables.count(); ++s) {
                    subvariable = subvariables.at(s);
                    compare_nom = subvariable->compareNom() > 0;
                    if (subvariable->value().contains("sum")) {
                        QString i_year = inspection_date.split(".").first();
                        if (i > 0 && inspections.at(i - 1).value("date").toString().split(".").first() == i_year &&
                            !Inspection::showDescriptionForInspectionType((Inspection::Type)inspections.at(i - 1).value("inspection_type").toInt())) {
                            continue;
                        } else {
                            int in = i;
                            for (; in < inspections.count(); ++in) {
                                if (inspections.at(in).value("date").toString().split(".").first() != i_year)
                                    break;
                                if (Inspection::showDescriptionForInspectionType((Inspection::Type)inspections.at(in).value("inspection_type").toInt()))
                                    break;
                            }
                            rowspan = in - i;
                        }
                    } else rowspan = 1;
                    ins_value = var_evaluation.evaluate(subvariable, inspections[i], nom_value);
                    compare_nom = !nom_value.isEmpty();
                    *row << writeTableVarCell(subvariable->type(), ins_value, nom_value, variable->colBg(),
                                              compare_nom, rowspan, subvariable->tolerance());
                }
            } else {
                compare_nom = variable->compareNom() > 0;
                if (variable->value().contains("sum")) {
                    QString i_year = inspection_date.split(".").first();
                    if (i > 0 && inspections.at(i - 1).value("date").toString().split(".").first() == i_year &&
                        !Inspection::showDescriptionForInspectionType((Inspection::Type)inspections.at(i - 1).value("inspection_type").toInt())) {
                        continue;
                    } else {
                        int in = i;
                        for (; in < inspections.count(); ++in) {
                            if (inspections.at(in).value("date").toString().split(".").first() != i_year)
                                break;
                            if (Inspection::showDescriptionForInspectionType((Inspection::Type)inspections.at(in).value("inspection_type").toInt()))
                                break;
                        }
                        rowspan = in - i;
                    }
                } else rowspan = 1;
                ins_value = var_evaluation.evaluate(variable, inspections[i], nom_value);
                compare_nom = !nom_value.isEmpty();
                *row << writeTableVarCell(variable->type(), ins_value, nom_value, variable->colBg(),
                                          compare_nom, rowspan, variable->tolerance());
            }
        }
    }

//*** Foot ***
    HTMLTableFoot *tfoot = table->tfoot();
    MTDictionary foot_functions;
    foot_functions.insert("sum", tr("Sum"));
    foot_functions.insert("avg", tr("Average"));
    for (int f = 0; f < foot_functions.count(); ++f) {
        if (!table_record.value(foot_functions.key(f)).toString().isEmpty()) {
            row = tfoot->addRow("class=\"border_top border_bottom\"");
            *(row->addHeaderCell()) << foot_functions.value(f);
            QStringList f_vars = table_record.listValue(foot_functions.key(f));
            for (int i = 0; i < table_vars.count(); ++i) {
                variable = var_evaluation.variable(table_vars.at(i));
                if (!variable) continue;
                bool is_in_foot = f_vars.contains(table_vars.at(i));
                if (variable->countSubvariables() > 0) {
                    QList<VariableEvaluation::Variable *> subvariables = variable->subvariables();
                    for (int s = 0; s < subvariables.count(); ++s) {
                        subvariable = subvariables.at(s);
                        is_in_foot = f_vars.contains(table_vars.at(i));
                        if (subvariable->type() != "float" && subvariable->type() != "int") is_in_foot = false;
                        cell = row->addCell();
                        cell->addClass(variable->colBg());
                        bool value_contains_sum = subvariable->value().contains(QRegularExpression("\\bsum\\b"));
                        if (is_in_foot) {
                            double value = 0.0; int num_ins = 0;
                            if (subvariable->value().isEmpty()) {
                                num_ins = inspections.count();
                                for (int ins = 0; ins < inspections.count(); ++ins) {
                                    value += inspections.at(ins).value(subvariable->id()).toDouble();
                                }
                            } else {
                                Expression expression(subvariable->value());
                                for (int ins = 0; ins < inspections.count(); ++ins) {
                                    if (value_contains_sum && ins > 0 &&
                                        inspections.at(ins - 1).value("date").toString().split(".").first()
                                            == inspections.at(ins).value("date").toString().split(".").first())
                                        continue;
                                    num_ins++;
                                    value += expression.evaluate(inspections[ins], circuit);
                                }
                            }
                            if (num_ins && (foot_functions.key(f) == "avg" || subvariable->unit() == "%"))
                                { value /= (double)num_ins; }
                            if (!qIsNaN(value))
                                *cell << value;
                        }
                    }
                } else {
                    if (variable->type() != "float" && variable->type() != "int") is_in_foot = false;
                    cell = row->addCell();
                    cell->addClass(variable->colBg());
                    bool value_contains_sum = variable->value().contains(QRegularExpression("\\bsum\\b"));
                    if (is_in_foot) {
                        double value = 0.0; int num_ins = 0;
                        if (variable->value().isEmpty()) {
                            num_ins = inspections.count();
                            for (int ins = 0; ins < inspections.count(); ++ins) {
                                value += inspections.at(ins).value(table_vars.at(i)).toDouble();
                            }
                        } else {
                            Expression expression(variable->value());
                            for (int ins = 0; ins < inspections.count(); ++ins) {
                                if (value_contains_sum && ins > 0 &&
                                    inspections.at(ins - 1).value("date").toString().split(".").first()
                                        == inspections.at(ins).value("date").toString().split(".").first())
                                    continue;
                                num_ins++;
                                value += expression.evaluate(inspections[ins], circuit);
                            }
                        }
                        if (num_ins && (foot_functions.key(f) == "avg" || variable->unit() == "%"))
                            { value /= (double)num_ins; }
                        if (!qIsNaN(value))
                            *cell << value;
                    }
                }
            }
        }
    }
    return table;
}

QStringList TableView::listDelayedWarnings(Warnings &warnings, const QVariantMap &circuit_attributes,
                                           QVariantMap &nominal_ins, const QString &last_entry_uuid,
                                           const QString &last_inspection_uuid)
{
    static const QSet<QString> inspection_interval_warnings = QSet<QString>()
        << Warnings::predefinedUUID(1200)
        << Warnings::predefinedUUID(1202)
        << Warnings::predefinedUUID(1204)
        << Warnings::predefinedUUID(1205)
        << Warnings::predefinedUUID(1206)
        << Warnings::predefinedUUID(1207)
        << Warnings::predefinedUUID(1210)
        << Warnings::predefinedUUID(1211)
        << Warnings::predefinedUUID(1212)
        << Warnings::predefinedUUID(1213);

    QStringList warnings_list;
    QVariantMap last_entry = Inspection(last_entry_uuid).list();
    QVariantMap last_inspection;
    if (last_inspection_uuid == last_entry_uuid) {
        last_inspection = last_entry;
    } else {
        last_inspection = Inspection(last_inspection_uuid).list();
    }

    while (warnings.next()) {
        int delay = warnings.value("delay").toInt();
        if (!delay)
            continue;

        QVariantMap *entry;
        if (inspection_interval_warnings.contains(warnings.value("uuid").toString())) {
            entry = &last_inspection;
            int interval = circuit_attributes.value("inspection_interval").toInt();
            if (interval)
                delay = interval;
        } else {
            entry = &last_entry;
        }

        if (QDate::fromString(entry->value("date").toString().split("-").first(), DATE_FORMAT).daysTo(QDate::currentDate()) < delay) {
            continue;
        }

        if (checkWarningConditions(warnings, circuit_attributes, nominal_ins, *entry)) {
            warnings_list << warnings.value("name").toString();
        }
    }

    return warnings_list;
}

void TableView::writeTableVarCell(MTTextStream &out, const QString &var_type, const QString &ins_value, const QString &nom_value,
                                  const QString &bg_class, bool compare_nom, int rowspan, double tolerance)
{
    out << writeTableVarCell(var_type, ins_value, nom_value, bg_class, compare_nom, rowspan, tolerance)->html();
}

HTMLTableCell *TableView::writeTableVarCell(const QString &var_type, const QString &ins_value, const QString &nom_value,
                                            const QString &bg_class, bool compare_nom, int rowspan, double tolerance)
{
    QString args = QString("rowspan=\"%1\"").arg(rowspan);
    if (var_type == "text" && !ins_value.isEmpty()) {
        args.append(QString("onmouseover=\"Tip('%1')\" onmouseout=\"UnTip()\"")
                    .arg(escapeString(escapeString(ins_value), true, true)));
    }
    HTMLTableCell *cell = new HTMLTableCell(args);
    if (!bg_class.isEmpty())
        cell->addClass(bg_class);
    QString value = tableVarValue(var_type, ins_value, nom_value, bg_class, compare_nom, tolerance);
    if (var_type == "text") {
        cell->addClass("wrap");
        HTMLDiv *container = new HTMLDiv;
        container->addClass("container");
        HTMLDiv *content = new HTMLDiv;
        content->addClass("content");
        *content << value;
        HTMLDiv *spacer = new HTMLDiv;
        spacer->addClass("spacer");
        *spacer << value;
        *container << content;
        *container << spacer;
        *container << "<span>&nbsp;</span>";
        *cell << container;
    } else {
        *cell << value;
    }
    return cell;
}

QString TableView::tableVarValue(const QString &var_type, const QString &ins_value, const QString &nom_value,
                                 const QString &bg_class, bool compare_nom, double tolerance, bool expand_text)
{
    if (var_type == "text") {
        if (expand_text) return escapeString(ins_value, false, true);
        return escapeString(ins_value);
    } else if (var_type == "string") {
        return escapeString(ins_value);
    } else if (var_type == "bool") {
        return (ins_value.toInt() ? tr("Yes") : tr("No"));
    } else if (!ins_value.isEmpty()) {
        if (compare_nom && settings->isCompareValuesChecked() && !nom_value.isEmpty()) {
            double double_value = ins_value.toDouble();
            return compareValues(nom_value.toDouble(), double_value, tolerance, bg_class).arg(FLOAT_ARG(double_value));
        } else if (var_type == "float") {
            return QLocale().toString(FLOAT_ROUND(ins_value.toDouble()), FLOAT_FORMAT, FLOAT_PRECISION);
        }
    }
    return ins_value;
}

QString TableView::title() const
{
    QString title;
    if (settings->isCircuitSelected()) {
        Circuit circuit(settings->selectedCircuitUUID());
        title = circuit.circuitName();
        if (title.isEmpty())
            title = circuit.circuitID();
        title.prepend(" - ");
    }
    return tr("Table of Inspections") + " - " + Customer(settings->selectedCustomerUUID()).companyName() + title;
}
