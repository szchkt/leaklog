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

#include "inspectionsview.h"

#include "global.h"
#include "mttextstream.h"
#include "records.h"
#include "viewtabsettings.h"
#include "mainwindowsettings.h"
#include "toolbarstack.h"
#include "htmlbuilder.h"

#include <QBuffer>

using namespace Global;

static QString attachmentImage()
{
    static QString image;
    if (image.isEmpty()) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        QIcon(":/images/images/attachment16.png").pixmap(16, 16).toImage().save(&buffer, "PNG");
        image = bytes.toBase64();
    }
    return image;
}

InspectionsView::InspectionsView(ViewTabSettings *settings):
    CircuitsView(settings)
{
}

QString InspectionsView::renderHTML(bool)
{
    int year = settings->toolBarStack()->filterSinceValue();
    QString customer_uuid = settings->selectedCustomerUUID();
    QString circuit_uuid = settings->selectedCircuitUUID();
    bool show_date_updated = settings->isShowDateUpdatedChecked();
    bool show_owner = settings->isShowOwnerChecked();
    bool show_notes = settings->isShowNotesChecked();
    bool most_recent_first = settings->isShowMostRecentFirstChecked();

    QString html; MTTextStream out(&html);

    writeServiceCompany(out);

    writeCustomersTable(out, customer_uuid);
    out << "<br>";
    writeCircuitsTable(out, customer_uuid, circuit_uuid, 8);

    if (settings->mainWindowSettings().circuitDetailsVisible()) {
        HTMLTable *compressors_table = circuitCompressorsTable(circuit_uuid);
        if (compressors_table) out << "<br>" << circuitCompressorsTable(circuit_uuid)->html();

        HTMLTable *units_table = circuitUnitsTable(circuit_uuid);
        if (units_table) out << "<br>" << units_table->html();
    }

    MTQuery inspections_query = Inspection::query({{"circuit_uuid", circuit_uuid}});
    if (!settings->toolBarStack()->isFilterEmpty()) {
        inspections_query.addFilter(settings->toolBarStack()->filterColumn(), settings->toolBarStack()->filterKeyword());
    }
    QString order_by = settings->mainWindowSettings().orderByForView((LinkParser::Customer << Link::MaxViewBits) | LinkParser::Circuit);
    if (order_by.isEmpty())
        order_by = "date";
    ListOfVariantMaps inspections = inspections_query.listAll("uuid, date, outside_interval, risks, rmds, notes, arno, inspector_uuid, "
                                                              "person_uuid, refr_add_am, refr_add_am_recy, refr_add_am_rege, refr_reco, "
                                                              "date_updated, updated_by, inspection_type, inspection_type_data, "
                                                              "(SELECT COUNT(uuid) FROM inspections_files WHERE inspection_uuid = inspections.uuid) AS file_count",
                                                              settings->appendDefaultOrderToColumn(order_by));
    if (year) {
        for (int i = 0; i < inspections.count();) {
            if (inspections.at(i).value("date").toString().split(".").first().toInt() < year) {
                inspections.removeAt(i);
            } else { ++i; }
        }
    }

    MultiMapOfVariantMaps inspectors(Inspector::query().mapAll("uuid", "person"));
    auto persons_query = Person::query();
    persons_query.addJoin("LEFT JOIN customers ON customer_uuid = customers.uuid");
    MultiMapOfVariantMaps persons(persons_query.mapAll("persons.uuid", "customer_uuid, name, company"));
    out << "<br><table cellspacing=\"0\" cellpadding=\"4\" style=\"width:100%;\" class=\"highlight\">";
    out << "<thead class=\"sticky\">";
    out << "<tr><th colspan=\"13\" style=\"font-size: medium; background-color: lightgoldenrodyellow;\">";
    out << "<a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/table\">";
    out << tr("Inspections and Repairs") << "</a></th></tr>";
    out << "<tr><th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:date\">" << tr("Date") << "</a></th>";
    out << "<th colspan=\"3\">" << variableNames().value("refr_add") << "</a></th>";
    out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:refr_reco\">" << variableNames().value("refr_reco") << "</a></th>";
    out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:inspector_uuid\">" << variableNames().value("inspector_uuid") << "</a></th>";
    out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:person_uuid\">" << variableNames().value("person_uuid") << "</a></th>";
    out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:risks\">" << variableNames().value("risks") << "</a></th>";
    out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:rmds\">" << variableNames().value("rmds") << "</a></th>";
    if (show_notes)
        out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:notes\">" << variableNames().value("notes") << "</a></th>";
    out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:arno\">" << variableNames().value("arno") << "</a></th>";
    if (show_date_updated)
        out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:date_updated\">" << tr("Date Updated") << "</a></th>";
    if (show_owner)
        out << "<th rowspan=\"2\"><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:updated_by\">" << tr("Author") << "</a></th>";
    out << "</tr>";
    out << "<tr>";
    out << "<th><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:refr_add_am\">" << variableNames().value("refr_add_am") << "</a></th>";
    out << "<th><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:refr_add_am_recy\">" << variableNames().value("refr_add_am_recy") << "</a></th>";
    out << "<th><a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid << "/order_by:refr_add_am_rege\">" << variableNames().value("refr_add_am_rege") << "</a></th>";
    out << "</tr></thead>";

    if (most_recent_first)
        writeCircuitDecommissioningReason(out, circuit_uuid);

    QString highlighted_uuid = settings->selectedInspectionUUID();
    for (int i = 0; i < inspections.count(); ++i) {
        QString uuid = inspections.at(i).value("uuid").toString();
        QString date = settings->mainWindowSettings().formatDateTime(inspections.at(i).value("date").toString());
        bool is_outside_interval = inspections.at(i).value("outside_interval").toInt();
        Inspection::Type inspection_type = (Inspection::Type)inspections.at(i).value("inspection_type").toInt();

        if (Inspection::showDescriptionForInspectionType(inspection_type)) {
            QString description = Inspection::descriptionForInspectionType(inspection_type, inspections.at(i).value("inspection_type_data").toString());

            if (!description.isEmpty()) {
                out << QString("<tr><td>%1</td><td colspan=\"11\">%2</td></tr>")
                    .arg(toolTipLink("customer/circuit/inspection", date,
                                     customer_uuid, circuit_uuid, uuid, ToolTipLinkItemRemove))
                    .arg(escapeString(description));
                continue;
            }
        }

        out << QString("<tr id=\"%3\" onclick=\"window.location = 'customer:%1/circuit:%2/%3'\" style=\"cursor: pointer;\"")
               .arg(customer_uuid).arg(circuit_uuid).arg((inspection_type == Inspection::Repair ? "repair:" : "inspection:") + uuid);
        if (uuid == highlighted_uuid)
            out << " class=\"selected\"";
        out << "><td>";
        if (inspection_type == Inspection::NominalInspection) { out << "<b>"; }
        else if (inspection_type == Inspection::Repair) { out << "<i>"; }
        out << toolTipLink(inspection_type == Inspection::Repair ? "customer/circuit/repair" : "customer/circuit/inspection",
                           date, customer_uuid, circuit_uuid, uuid);
        if (is_outside_interval) { out << "*"; }
        if (inspection_type == Inspection::NominalInspection) { out << "</b>"; }
        else if (inspection_type == Inspection::Repair) { out << "</i>"; }
        if (inspections.at(i).value("file_count").toInt()) {
            out << "&nbsp;<a href=\"customer:" << customer_uuid << "/circuit:" << circuit_uuid
                << "/" << (inspection_type == Inspection::Repair ? "repair:" : "inspection:") << uuid << "/images"
                << "\"><img width=\"16\" height=\"16\" src=\"data:image/png;base64," << attachmentImage()
                << "\" alt=\"" << tr("Images") << "\" style=\"vertical-align: bottom;\"></a>";
        }
        out << "</td>";
        out << "<td>" << inspections.at(i).value("refr_add_am").toDouble() << "&nbsp;" << QApplication::translate("Units", "kg") << "</td>";
        out << "<td>" << inspections.at(i).value("refr_add_am_recy").toDouble() << "&nbsp;" << QApplication::translate("Units", "kg") << "</td>";
        out << "<td>" << inspections.at(i).value("refr_add_am_rege").toDouble() << "&nbsp;" << QApplication::translate("Units", "kg") << "</td>";
        out << "<td>" << inspections.at(i).value("refr_reco").toDouble() << "&nbsp;" << QApplication::translate("Units", "kg") << "</td>";
        auto inspector_uuid = inspections.at(i).value("inspector_uuid").toString();
        auto inspector = inspectors.value(inspector_uuid);
        out << "<td>" << escapeString(inspector.value("person", inspector_uuid).toString()) << "</td>";
        auto person_uuid = inspections.at(i).value("person_uuid").toString();
        auto person = persons.value(person_uuid);
        out << "<td>" << escapeString(person.value("name", person_uuid).toString());
        if (person.value("customer_uuid", customer_uuid).toString() != customer_uuid) {
            auto company = person.value("company").toString();
            if (!company.isEmpty()) {
                out << " (" << escapeString(company) << ")";
            }
        }
        out << "</td>";
        QString risks = inspections.at(i).value("risks").toString();
        if (!risks.isEmpty()) {
            out << "<td class=\"wrap\" onmouseover=\"Tip('" << escapeString(escapeString(risks), true, true);
            out << "')\" onmouseout=\"UnTip()\">" << ellipsis(risks, true) << "</td>";
        } else {
            out << "<td></td>";
        }
        QString rmds = inspections.at(i).value("rmds").toString();
        if (!rmds.isEmpty()) {
            out << "<td class=\"wrap\" onmouseover=\"Tip('" << escapeString(escapeString(rmds), true, true);
            out << "')\" onmouseout=\"UnTip()\">" << ellipsis(rmds, true) << "</td>";
        } else {
            out << "<td></td>";
        }
        if (show_notes) {
            QString notes = inspections.at(i).value("notes").toString();
            if (!notes.isEmpty()) {
                out << "<td class=\"wrap\" onmouseover=\"Tip('" << escapeString(escapeString(notes), true, true);
                out << "')\" onmouseout=\"UnTip()\">" << ellipsis(notes, true) << "</td>";
            } else {
                out << "<td></td>";
            }
        }
        out << "<td>" << MTVariant(inspections.at(i).value("arno")) << "</td>";
        if (show_date_updated)
            out << "<td>" << settings->mainWindowSettings().formatDateTime(inspections.at(i).value("date_updated")) << "</td>";
        if (show_owner)
            out << "<td>" << escapeString(inspections.at(i).value("updated_by")) << "</td>";
        out << "</tr>";
    }

    if (!most_recent_first)
        writeCircuitDecommissioningReason(out, circuit_uuid);

    out << "</table>";

    return viewTemplate("circuit").arg(html);
}

void InspectionsView::writeCircuitDecommissioningReason(MTTextStream &out, const QString &circuit_uuid)
{
    Circuit circuit(circuit_uuid);
    if (circuit.status() != Circuit::Commissioned && !circuit.reasonForDecommissioning().isEmpty()) {
        out << QString("<tr><td>%1</td><td colspan=\"11\">%2</td></tr>")
            .arg(settings->mainWindowSettings().formatDate(circuit.stringValue("decommissioning")))
            .arg(escapeString(circuit.stringValue("decommissioning_reason")));
    }
}

QString InspectionsView::title() const
{
    Circuit circuit(settings->selectedCircuitUUID());
    QString title = circuit.circuitName();
    return tr("Inspections")
            + " - " + Customer(settings->selectedCustomerUUID()).companyName()
            + " - " + QString(title.isEmpty() ? circuit.circuitID() : title);
}
