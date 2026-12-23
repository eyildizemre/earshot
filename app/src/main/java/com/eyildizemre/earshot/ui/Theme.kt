// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.em
import androidx.compose.ui.unit.sp
import com.eyildizemre.earshot.R

/**
 * Earshot's colours: a near-black ground with warm text, as on eyildizemre.com,
 * and one amber accent for what can be acted on and what is chosen.
 */
object Palette {
    val background = Color(0xFF0D0D0F)
    val surface = Color(0xFF16161A)
    val line = Color(0xFF2A2A31)
    val text = Color(0xFFE8E4DC)
    val muted = Color(0xFF8A8792)
    val accent = Color(0xFFE8A13A)
    val onAccent = Color(0xFF141110)
    val error = Color(0xFFE3806A)
}

private val colors = darkColorScheme(
    primary = Palette.accent,
    onPrimary = Palette.onAccent,
    secondary = Palette.muted,
    onSecondary = Palette.background,
    background = Palette.background,
    onBackground = Palette.text,
    surface = Palette.surface,
    onSurface = Palette.text,
    surfaceVariant = Palette.surface,
    onSurfaceVariant = Palette.muted,
    surfaceContainer = Palette.surface,
    surfaceContainerHigh = Palette.surface,
    surfaceContainerHighest = Palette.surface,
    outline = Palette.line,
    outlineVariant = Palette.line,
    error = Palette.error,
)

/** Serif throughout, as on the site; the system's serif, nothing bundled. */
private val typography = Typography().run {
    fun TextStyle.serif() = copy(fontFamily = FontFamily.Serif)
    copy(
        titleLarge = titleLarge.serif(),
        titleMedium = titleMedium.serif(),
        bodyLarge = bodyLarge.serif(),
        bodyMedium = bodyMedium.serif(),
        bodySmall = bodySmall.serif(),
        labelLarge = labelLarge.serif(),
        labelMedium = labelMedium.serif(),
    )
}

/** The rounding of every box and button: slight, as on the site. */
val Corners = RoundedCornerShape(4.dp)

@Composable
fun EarshotTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = colors, typography = typography, content = content)
}

/** The bar over every screen: the mark and the name, an action on the right, a faint accent line below. */
@Composable
fun Header(action: String, onAction: () -> Unit) {
    Column(Modifier.background(Palette.surface)) {
        Row(
            Modifier.fillMaxWidth().padding(start = 20.dp, end = 8.dp, top = 12.dp, bottom = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Image(painterResource(R.drawable.mark), contentDescription = null, modifier = Modifier.size(26.dp))
            Text(
                stringResource(R.string.app_name),
                color = Palette.text,
                fontFamily = FontFamily.Serif,
                fontSize = 22.sp,
                letterSpacing = 0.04.em,
                modifier = Modifier.padding(start = 10.dp).weight(1f),
            )
            TextButton(onClick = onAction) { Label(action) }
        }
        Box(Modifier.fillMaxWidth().height(1.dp).background(Palette.accent.copy(alpha = 0.12f)))
    }
}

/** Small capitals with wide tracking: section names and quiet actions, as the site's navigation. */
@Composable
fun Label(text: String, modifier: Modifier = Modifier, color: Color = Palette.muted) {
    Text(
        // In the user's language: Turkish has its own capital for i.
        text.uppercase(LocalConfiguration.current.locales[0]),
        color = color,
        fontFamily = FontFamily.Serif,
        fontSize = 12.sp,
        letterSpacing = 0.12.em,
        modifier = modifier,
    )
}

/** An outlined button; when [chosen], the outline and text turn to the accent over a faint fill. */
@Composable
fun Choice(text: String, chosen: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier) {
    OutlinedButton(
        onClick = onClick,
        modifier = modifier,
        shape = Corners,
        border = BorderStroke(1.dp, if (chosen) Palette.accent else Palette.line),
        colors = ButtonDefaults.outlinedButtonColors(
            containerColor = if (chosen) Palette.accent.copy(alpha = 0.1f) else Color.Transparent,
            contentColor = if (chosen) Palette.accent else Palette.text,
        ),
        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 10.dp),
    ) {
        Text(text, fontFamily = FontFamily.Serif, fontSize = 14.sp, maxLines = 1)
    }
}

/** A filled accent button, for the one main action of a screen. */
@Composable
fun MainAction(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true) {
    Button(
        onClick = onClick,
        enabled = enabled,
        modifier = modifier,
        shape = Corners,
        colors = ButtonDefaults.buttonColors(containerColor = Palette.accent, contentColor = Palette.onAccent),
    ) {
        Text(text, fontFamily = FontFamily.Serif, fontSize = 15.sp)
    }
}
